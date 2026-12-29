//! Every type of Rust that has a `Val`, on every way between Rust and compiled code.
mod common;
use common::on_every_backend;
use nautilus_jit::prelude::*;
use nautilus_jit::Castable;
use std::fmt::Debug;
use std::sync::Arc;

#[repr(C)]
#[derive(Clone, Copy)]
struct Field<T> {
    before: u8,
    value: T,
    after: u8,
}

/// The values as their bytes: `NaN` and `-0.0` have to arrive as they are, too.
trait Bytes: Copy {
    fn bytes(self) -> Vec<u8>;
}

fn same<T: Bytes>(way: &str, got: T, expected: T) {
    let kind = std::any::type_name::<T>();
    assert_eq!(got.bytes(), expected.bytes(), "{kind}, {way}");
}

fn identity<T: Castable>(x: T) -> T {
    std::hint::black_box(x)
}
fn fallible<T: Castable>(x: T, fail: bool) -> Result<T, String> {
    if fail {
        Err("failed".to_owned())
    } else {
        Ok(x)
    }
}

fn every_way<T: Castable + Bytes + Debug + Send + Sync>(engine: &Engine, values: &[T]) {
    let through = engine.compile_fn(|x: Val<T>| x).unwrap();
    let direct = through.direct().unwrap();
    let native = engine.compile_fn(|x: Val<T>| invoke(identity::<T>, (x,))).unwrap();
    let plain = engine
        .compile_fn(|x: Val<T>| invoke_no_throw(identity::<T>, (x,)))
        .unwrap()
        .direct()
        .unwrap();
    let result = engine
        .compile_fn(|x: Val<T>, fail: Val<bool>| invoke(fallible::<T>, (x, fail)))
        .unwrap();
    let chosen = engine
        .compile_fn(|c: Val<bool>, a: Val<T>, b: Val<T>| {
            let var = Var::new(b);
            if_(c, || var.set(a));
            select(c, var.get(), b)
        })
        .unwrap();
    let reverse = engine
        .compile_fn(|from: Slice<T>, to: SliceMut<T>| {
            from.for_each_indexed(|i, x| to.set(to.len() - 1 - i, x));
        })
        .unwrap();
    let stack = engine
        .compile_fn(|x: Val<T>| {
            let (slot, array) = (stack_slot::<T>(), stack_array::<T>(3));
            // SAFETY: both are written first, and the index is in the array
            unsafe {
                slot.store(x);
                array.at(2).store(slot.load());
                array.at(2).load()
            }
        })
        .unwrap();
    let field = engine
        .compile_fn(|rows: SliceMut<Field<T>>, x: Val<T>| {
            // `field!` does not take a type with parameters
            let offset = std::mem::offset_of!(Field<T>, value) as isize;
            let value = rows.at(1).byte_add(offset).cast_ptr::<T>();
            // SAFETY: `at` checks the index
            unsafe {
                let old = value.load();
                value.store(x);
                old
            }
        })
        .unwrap();
    let binding = Binding::<T>::new("value");
    let mut module = Module::new();
    // SAFETY: nobody writes to the value
    let bound = module.function("bound", || unsafe { binding.as_ptr().load() }).unwrap();
    let inner = module.internal_function("inner", |x: Val<T>| x).unwrap();
    let outer = module.function("outer", |x: Val<T>| inner.call(x)).unwrap();

    for (i, &x) in values.iter().enumerate() {
        let other = values[(i + 1) % values.len()];
        same("argument and result", through.call(x).unwrap(), x);
        same("direct call", direct.call(x), x);
        same("invoke", native.call(x).unwrap(), x);
        same("invoke_no_throw", plain.call(x), x);
        same("invoke with a `Result`", result.call(x, false).unwrap(), x);
        assert_eq!(result.call(x, true).unwrap_err().to_string(), "failed");
        same("true", chosen.call(true, x, other).unwrap(), x);
        same("false", chosen.call(false, x, other).unwrap(), other);
        same("stack", stack.call(x).unwrap(), x);

        let constant = engine.compile_fn(|| Val::from(x)).unwrap();
        same("constant", constant.call().unwrap(), x);
        let constant = engine.compile_fn(|| invoke(identity::<T>, (x,))).unwrap();
        same("constant argument", constant.call().unwrap(), x);
        let table = engine
            .compile_fn(|i: Val<usize>| constant_slice(&[other, x]).get(i))
            .unwrap();
        same("constant table", table.call(1).unwrap(), x);

        let row = Field {
            before: 0xAA,
            value: other,
            after: 0x55,
        };
        let mut rows = [row; 3];
        same("field, load", field.call(&mut rows, x).unwrap(), other);
        same("field, store", rows[1].value, x);
        same("the element before", rows[0].value, other);
        same("the element behind", rows[2].value, other);
        assert!(rows.iter().all(|row| (row.before, row.after) == (0xAA, 0x55)));

        let mut options = Options::new();
        options.bind(&binding, Arc::new(x));
        let executable = engine.compile_with(&module, &options).unwrap();
        same("binding", executable.function(&bound).call().unwrap(), x);
        same("call in the module", executable.function(&outer).call(x).unwrap(), x);
        let found = executable.find::<fn(T) -> T>("outer").unwrap();
        same("found by name", found.call(x).unwrap(), x);
    }
    let mut reversed = values.to_vec();
    reverse.call(values, &mut reversed).unwrap();
    for (&got, &expected) in reversed.iter().zip(values.iter().rev()) {
        same("slice", got, expected);
    }
}

macro_rules! every_type {
    ($($test:ident: $type:ty = $values:expr;)*) => {$(
        impl Bytes for $type {
            fn bytes(self) -> Vec<u8> {
                self.to_ne_bytes().to_vec()
            }
        }
        #[test]
        fn $test() {
            on_every_backend(|engine| every_way::<$type>(engine, &$values));
        }
    )*};
}
impl Bytes for bool {
    fn bytes(self) -> Vec<u8> {
        vec![u8::from(self)]
    }
}
#[test]
fn type_bool() {
    on_every_backend(|engine| every_way(engine, &[true, false]));
}
every_type! {
    type_i8: i8 = [i8::MIN, -1, 0, 1, i8::MAX];
    type_i16: i16 = [i16::MIN, -1, 0, 0x80, i16::MAX];
    type_i32: i32 = [i32::MIN, -1, 0, 0x8000, i32::MAX];
    type_i64: i64 = [i64::MIN, -1, 0, 0x8000_0000, i64::MAX];
    type_isize: isize = [isize::MIN, -1, isize::MAX];
    type_u8: u8 = [0, 1, 0x80, u8::MAX];
    type_u16: u16 = [0, 0x80, 0x8000, u16::MAX];
    type_u32: u32 = [0, 0x8000, 0x8000_0000, u32::MAX];
    type_u64: u64 = [0, 0x8000_0000, 1 << 63, u64::MAX];
    type_usize: usize = [0, 1 << 63, usize::MAX];
    type_f32: f32 = [0.0, -0.0, 1.5, f32::MIN_POSITIVE / 2.0, f32::MAX, f32::NEG_INFINITY, f32::NAN];
    type_f64: f64 = [0.0, -0.0, 0.1, f64::MIN_POSITIVE / 2.0, f64::MAX, f64::NEG_INFINITY, f64::NAN];
}

/// A function of Rust may rely on the upper bits of a register, so that compiled code has to clear or extend them.
#[test]
fn narrow_values_are_extended() {
    fn wide<T: Into<i64> + Castable>(x: T) -> i64 {
        std::hint::black_box(x.into())
    }
    fn index(x: bool) -> i64 {
        [10, 20][usize::from(x)]
    }
    on_every_backend(|engine| {
        macro_rules! narrow {
            ($($type:ident)*) => {$(
                let arithmetic = engine.compile_fn(|a: Val<$type>, b: Val<$type>| invoke(wide::<$type>, (a * b + 1,))).unwrap();
                let cast = engine.compile_fn(|a: Val<u64>| invoke(wide::<$type>, (a.cast::<$type>(),))).unwrap();
                let direct = engine.compile_fn(|a: Val<$type>, b: Val<$type>| a * b + 1).unwrap().direct().unwrap();
                for (a, b) in [($type::MAX, 3), ($type::MAX, $type::MAX), ($type::MIN, 5)] {
                    let expected = a.wrapping_mul(b).wrapping_add(1);
                    assert_eq!(arithmetic.call(a, b).unwrap(), i64::from(expected));
                    assert_eq!(wide(direct.call(a, b)), i64::from(expected));
                }
                for a in [0xFFFF_FFFF_FFFF_FF81, 0x1234_5678_9ABC_8001, u64::MAX] {
                    assert_eq!(cast.call(a).unwrap(), i64::from(a as $type));
                }
            )*};
        }
        narrow! { i8 i16 i32 u8 u16 u32 }
        let truth = engine
            .compile_fn(|x: Val<i64>| invoke(index, (x.cast::<bool>(),)))
            .unwrap();
        for x in [0, 1, 2, 256, -1, 1 << 40] {
            assert_eq!(truth.call(x).unwrap(), if x == 0 { 10 } else { 20 });
        }
    });
}

/// Arguments of all sizes in registers and on the stack.
#[test]
fn twelve_types_in_one_call() {
    type Mixed = (u8, f32, i16, f64, bool, u32, i64, u8, i8, f32, u16, bool);
    #[allow(clippy::too_many_arguments)]
    fn digest(a: u8, b: f32, c: i16, d: f64, e: bool, f: u32, g: i64, h: u8, i: i8, j: f32, k: u16, l: bool) -> f64 {
        let words = [
            a.into(),
            b.into(),
            c.into(),
            d,
            u8::from(e).into(),
            f.into(),
            g as f64,
            h.into(),
            i.into(),
            j.into(),
            k.into(),
            u8::from(l).into(),
        ];
        words.iter().fold(0.0, |sum, word| sum * 3.0 + word)
    }
    let (a, b, c, d, e, f, g, h, i, j, k, l): Mixed = (
        255,
        1.5,
        -2,
        2.5,
        true,
        u32::MAX,
        -9,
        255,
        i8::MIN,
        3.5,
        u16::MAX,
        false,
    );
    // every narrow one wraps around on the way
    let expected = digest(0, b, -3, d, false, 0, g, 0, i8::MAX, j, 0, true);
    on_every_backend(|engine| {
        #[rustfmt::skip]
        let mixed = engine
            .compile_fn(
                |a: Val<u8>, b: Val<f32>, c: Val<i16>, d: Val<f64>, e: Val<bool>, f: Val<u32>, g: Val<i64>, h: Val<u8>,
                 i: Val<i8>, j: Val<f32>, k: Val<u16>, l: Val<bool>| {
                    invoke_no_throw(digest, (a + 1, b, c - 1, d, !e, f + 1, g, h + 1, i - 1, j, k + 1, !l))
                },
            )
            .unwrap();
        assert_eq!(mixed.call(a, b, c, d, e, f, g, h, i, j, k, l).unwrap(), expected);
        assert_eq!(
            mixed.direct().unwrap().call(a, b, c, d, e, f, g, h, i, j, k, l),
            expected
        );
    });
}

/// Pointers to types that have no `Val` go through compiled code, and Rust gets them back.
#[test]
fn pointers_to_rust_types() {
    struct Names(Vec<String>);
    fn length(names: *const Names, index: usize) -> usize {
        // SAFETY: the caller of the compiled function passed one that is alive
        unsafe { &*names }.0[index].len()
    }
    fn push(names: *mut Names, count: u32) {
        // SAFETY: as above, and nothing else refers to it
        unsafe { &mut *names }.0.push("x".repeat(count as usize));
    }
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|names: Ptr<Names>, count: Val<u32>| {
                invoke(push, (names, count));
                invoke(length, (names.cast_const(), 0)) + invoke(length, (names.cast_const(), 1))
            })
            .unwrap();
        let mut names = Names(vec!["four".to_owned()]);
        // SAFETY: the pointer is that of `names`
        assert_eq!(unsafe { f.call_unchecked(&mut names, 3) }.unwrap(), 7);
        assert_eq!(names.0, ["four", "xxx"]);
        let through = engine.compile_fn(|p: ConstPtr<Names>| p).unwrap();
        // SAFETY: nothing reads from it
        assert_eq!(unsafe { through.call_unchecked(&names) }.unwrap(), &raw const names);
    });
}
