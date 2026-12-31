//! Tiers, options, bindings, imports and images.
mod common;
use common::on_every_backend;
use nautilus_jit::prelude::*;
use nautilus_jit::{import, symbol, AotOptions, Error, Image, Promotion};
use std::sync::Arc;

#[test]
fn an_unknown_backend_is_an_error() {
    let error = Engine::builder().backend("abacus").build();
    assert!(
        matches!(&error, Err(Error::Unavailable(message)) if message.contains("abacus")),
        "{error:?}"
    );
}

#[test]
fn tiers() {
    // two fast tiers, which every library has
    let engine = Engine::builder()
        .option("engine.tiered.tier0", "tbc")
        .option("engine.tiered.tier1", "asmjit")
        .option("engine.tiered.promotion", "manual")
        .build()
        .unwrap();
    let mut module = Module::new();
    let f = module.function("f", |x: Val<i64>| x + 1).unwrap();
    let executable = engine.compile(&module).unwrap();
    let f = executable.function(&f);
    assert_eq!(f.call(1).unwrap(), 2);
    if engine.backend_name().starts_with("tiered") {
        executable.promote();
        assert!(executable.wait_for_promotion(None));
        assert_eq!(executable.promotion(), Promotion::Done);
    }
    assert_eq!(executable.tier(), 1);
    assert_eq!(f.call(1).unwrap(), 2);
    assert!(executable.explain().unwrap().contains('f'));
}

#[test]
fn bindings_give_a_module_its_data() {
    on_every_backend(|engine| {
        let table = Binding::<[i64; 3]>::new("table");
        let counter = Binding::<u32>::new("counter");
        let mut module = Module::new();
        let f = module
            .function("f", |i: Val<isize>| unsafe {
                counter.as_mut_ptr().store(counter.as_ptr().load() + 1);
                table.as_ptr().cast_ptr::<i64>().at(i).load()
            })
            .unwrap();
        assert!(matches!(engine.compile(&module), Err(Error::Link(_))));

        let mut count = Box::new(0u32);
        for scale in [1, 10] {
            let data = Arc::new([scale, 2 * scale, 3 * scale]);
            let mut options = Options::new();
            options.bind(&table, data.clone());
            // SAFETY: `count` lives longer than the executable
            unsafe { options.bind_ptr(&counter, &mut *count) };
            let executable = engine.compile_with(&module, &options).unwrap();
            drop(options);
            let f = executable.function(&f);
            drop(executable);
            assert_eq!(Arc::strong_count(&data), 2, "the code keeps the data alive");
            assert_eq!(f.call(2).unwrap(), 3 * scale);
            drop(f);
            assert_eq!(Arc::strong_count(&data), 1);
        }
        assert_eq!(*count, 2);
    });
}

#[test]
fn modules_import_from_each_other() {
    on_every_backend(|engine| {
        let mut library = Module::named("library").unwrap();
        library.function("half", |x: Val<i64>| x >> 1).unwrap();
        library.function("ratio", |a: Val<i64>, b: Val<i64>| a / b).unwrap();
        let library = engine.compile(&library).unwrap();

        // SAFETY: the signatures above
        let (half, ratio) = unsafe {
            (
                import::<fn(i64) -> i64>("library", "half").no_throw(),
                import::<fn(i64, i64) -> i64>("library", "ratio"),
            )
        };
        let f = engine
            .compile_fn(|a: Val<i64>, b: Val<i64>| half.call(a) + ratio.call(a, b))
            .unwrap();
        drop(library);
        assert_eq!(f.call(10, 5).unwrap(), 7);
        assert!(matches!(f.call(10, 0), Err(Error::Exception(_))));

        let missing = unsafe { import::<fn(i64) -> i64>("library", "third") };
        assert!(matches!(
            engine.compile_fn(|a: Val<i64>| missing.call(a)),
            Err(Error::Link(_))
        ));
    });
}

fn lookup(key: i64) -> Result<i64, String> {
    if key == 13 {
        Err("no 13".to_owned())
    } else {
        Ok(key + 1000)
    }
}
extern "C" fn negate(x: i64) -> i64 {
    -x
}

#[test]
fn an_image_is_loaded_by_name() {
    on_every_backend(|engine| {
        let backend = engine.backend_name();
        // SAFETY: the function stays where it is
        let symbols = unsafe {
            Symbols::new()
                .function("lookup", lookup)
                .address("negate", negate as *const ())
        };
        let engine = Engine::builder()
            .backend(&backend)
            .symbols(symbols.clone())
            .build()
            .unwrap();
        let offset = Binding::<i64>::new("offset");
        let mut module = Module::named("prices").unwrap();
        // SAFETY: the signature of `negate`, and `offset` is bound to a value that nobody changes
        let negate = unsafe { symbol::<fn(i64) -> i64>("negate") };
        module
            .function("sum", |keys: Slice<i64>, first: Val<usize>| {
                let sum = Var::new(negate.call(keys.get(first)));
                keys.for_each(|key| sum.set(sum + invoke(lookup, (key,)) + unsafe { offset.as_ptr().load() }));
                sum.get()
            })
            .unwrap();
        let mut options = Options::new();
        options.bind(&offset, Arc::new(1));
        let executable = engine.compile_with(&module, &options).unwrap();
        let image = executable.save(None).unwrap();

        let info = image.info().unwrap();
        assert!(info.portable, "{}", info.text);
        assert_eq!(
            (info.module.as_str(), info.functions.as_slice()),
            ("prices", &["sum".to_owned()][..])
        );
        assert_eq!((info.bindings[0].name.as_str(), info.bindings[0].size), ("offset", 8));

        // another engine, which takes the symbols for this load only
        let other = Engine::builder().backend(&backend).build().unwrap();
        let mut options = Options::new();
        options.bind(&offset, Arc::new(2)).symbols(&symbols);
        // SAFETY: the image was made above
        let loaded = unsafe { other.load(&Image::from_bytes(image.as_bytes()), &options) }.unwrap();
        drop((options, other, engine, executable));
        let sum = loaded.find::<fn(Slice<i64>, usize) -> i64>("sum").unwrap();
        assert_eq!(sum.call(&[1, 2], 0).unwrap(), 2006);
        assert!(matches!(&sum.call(&[1, 13], 0), Err(Error::Exception(e)) if e.to_string() == "no 13"));
        assert!(matches!(sum.call(&[1], 1), Err(Error::Exception(_))));
        assert!(matches!(
            loaded.find::<fn(f64) -> i64>("sum"),
            Err(Error::Signature { .. })
        ));
    });
}

#[test]
fn an_object_for_the_linker() {
    let engine = Engine::new().unwrap();
    let mut module = Module::named("kernels").unwrap();
    module.function("next", |x: Val<i64>| x + 1).unwrap();
    match engine.compile(&module).unwrap().emit_object(&AotOptions::new()) {
        Ok(emitted) => {
            assert!(emitted.object.starts_with(b"\x7fELF") || emitted.object.starts_with(b"\xcf\xfa\xed\xfe"));
            assert!(
                emitted.header.contains("int64_t kernels_next(int64_t p0);"),
                "{}",
                emitted.header
            );
        }
        Err(error) => assert!(matches!(error, Error::Unavailable(_)), "{error}"), // no MLIR, or no ELF
    }
    let mut options = AotOptions::new();
    options.cpp = true;
    match engine.compile(&module).unwrap().emit_object(&options) {
        Ok(emitted) => assert!(String::from_utf8(emitted.object).unwrap().contains("kernels_next")),
        Err(error) => assert!(matches!(error, Error::Unavailable(_)), "{error}"),
    }
    let mut module = Module::new();
    module.function("f", |x: Val<i64>| invoke(lookup, (x,))).unwrap();
    let error = engine.compile(&module).unwrap().emit_object(&AotOptions::new());
    assert!(matches!(error, Err(Error::Unavailable(_))));
}

#[test]
fn an_image_without_names_is_not_portable() {
    let engine = Engine::new().unwrap();
    let mut module = Module::new();
    module.function("f", |x: Val<i64>| invoke(lookup, (x,))).unwrap();
    let executable = engine.compile(&module).unwrap();
    assert!(!executable.save(None).unwrap().info().unwrap().portable);
    let symbols = Symbols::new().function("lookup", lookup);
    assert!(executable.save(Some(&symbols)).unwrap().info().unwrap().portable);
    assert!(matches!(
        Image::from_bytes(*b"no image").info(),
        Err(Error::InvalidImage(_))
    ));
    // SAFETY: it is rejected
    let error = unsafe { engine.load(&Image::from_bytes(*b"no image"), &Options::new()) };
    assert!(matches!(error, Err(Error::InvalidImage(_))));
}

/// Any safe code can give a name to any function. One that takes something else must not be called for it.
#[test]
fn a_name_belongs_to_a_signature() {
    fn takes_u8(x: u8) -> i64 {
        x.into()
    }
    fn takes_bool(x: bool) -> i64 {
        [10, 20][usize::from(x)]
    }
    fn nothing(_: usize, _: usize) {}
    fn twice(x: u8) -> i64 {
        2 * i64::from(x)
    }
    on_every_backend(|engine| {
        let engine = Engine::builder()
            .backend(&engine.backend_name())
            .symbols(Symbols::new().function("f", takes_u8).function_no_throw("g", takes_u8))
            .build()
            .unwrap();
        let mut module = Module::new();
        let f = module.function("f", |x: Val<u8>| invoke(takes_u8, (x,))).unwrap();
        let set = module
            .function("set", |s: SliceMut<u8>, i: Val<usize>| s.set(i, 1))
            .unwrap();
        let compile = |symbols: Symbols| engine.compile_with(&module, Options::new().symbols(&symbols));
        for wrong in [
            Symbols::new().function("f", takes_bool),
            Symbols::new().function("f: fn(u8) -> i64", takes_bool),
            Symbols::new().function_no_throw("f", takes_u8),
        ] {
            let error = compile(wrong).unwrap_err();
            assert!(
                matches!(&error, Error::Link(text) if text.contains("f: fn(u8) -> i64")),
                "{error}"
            );
        }
        let right = Symbols::new()
            .function("f", twice)
            .function("nautilus-jit.out_of_bounds", nothing);
        let executable = compile(right).unwrap();
        assert_eq!(executable.function(&f).call(77).unwrap(), 154);
        let mut bytes = [0; 8];
        let error = executable.function(&set).call(&mut bytes[..4], 6).unwrap_err();
        assert!(error.to_string().contains("index out of bounds"), "{error}");
        assert_eq!(bytes, [0; 8]);
    });
}

/// With optimizations the compiler merges functions that have the same code, and with it their addresses.
#[test]
fn functions_with_the_same_code_keep_their_names() {
    fn next(x: i64) -> i64 {
        x.wrapping_add(1)
    }
    fn successor(x: i64) -> i64 {
        x.wrapping_add(1)
    }
    fn after(x: u64) -> u64 {
        x.wrapping_add(1)
    }
    let symbols = Symbols::new()
        .function("next", next)
        .function("successor", successor)
        .function("after", after)
        .function_no_throw("next", next)
        .function_no_throw("successor", successor)
        .function_no_throw("after", after);
    on_every_backend(|engine| {
        let mut module = Module::new();
        module
            .function("f", |x: Val<i64>| invoke(next, (x,)) + invoke_no_throw(successor, (x,)))
            .unwrap();
        let image = engine.compile(&module).unwrap().save(Some(&symbols)).unwrap();
        let info = image.info().unwrap();
        assert!(info.portable, "{}", info.text);
        // another program, in which they do different things
        let mut options = Options::new();
        options.symbols(
            &Symbols::new()
                .function("next", |x: i64| x + 10)
                .function_no_throw("successor", |x: i64| x + 100),
        );
        // SAFETY: the image was made above
        let loaded = unsafe { engine.load(&image, &options) }.unwrap();
        assert_eq!(loaded.find::<fn(i64) -> i64>("f").unwrap().call(0).unwrap(), 110);
    });
}

/// A second tier looks the names up in the background, when what they were given with may be gone.
#[test]
fn the_symbols_of_a_compile_live_as_long_as_it_needs_them() {
    fn increment(x: i64) -> i64 {
        x + 1
    }
    let symbols = || Symbols::new().function("increment", increment);
    // default tiers: the second one is the slowest that the library has
    let engine = Engine::builder()
        .symbols(symbols())
        .option("engine.tiered.promotion", "manual")
        .build()
        .unwrap();
    for i in 0..100 {
        let mut module = Module::new();
        let f = module.function("f", |x: Val<i64>| invoke(increment, (x,))).unwrap();
        let mut options = Options::new();
        options.symbols(&symbols());
        let executable = engine.compile_with(&module, &options).unwrap();
        drop(options);
        assert_eq!(executable.function(&f).call(i).unwrap(), i + 1);
        executable.promote();
        std::thread::sleep(std::time::Duration::from_micros(20 * i as u64));
        drop(executable);
        // takes the memory that the table would have left
        std::hint::black_box((0..200).map(|i| vec![0x41u8; 16 + i]).collect::<Vec<_>>());
    }
}

#[test]
fn a_module_is_text() {
    let mut module = Module::new();
    module.function("answer", |x: Val<i64>| x + 42).unwrap();
    assert!(module.to_ir_text().unwrap().contains("answer"));
}
