//! The plugin aot.
#![cfg(feature = "aot")]
use nautilus_jit::aot::Options;
use nautilus_jit::prelude::*;
use nautilus_jit::Error;

fn lookup(x: i64) -> i64 {
    x
}

#[test]
fn an_object_for_the_linker() {
    let engine = Engine::new().unwrap();
    let mut module = Module::named("kernels").unwrap();
    module.function("next", |x: Val<i64>| x + 1).unwrap();
    match engine.compile(&module).unwrap().emit_object(&Options::new()) {
        Ok(emitted) => {
            // ELF or 64-bit Mach-O
            assert!(emitted.object.starts_with(b"\x7fELF") || emitted.object.starts_with(b"\xcf\xfa\xed\xfe"));
            assert!(
                emitted.header.contains("int64_t kernels_next(int64_t p0);"),
                "{}",
                emitted.header
            );
        }
        Err(error) => assert!(matches!(error, Error::Unavailable(_)), "{error}"), // no MLIR
    }
    let mut module = Module::new();
    module.function("f", |x: Val<i64>| invoke(lookup, (x,))).unwrap();
    let error = engine.compile(&module).unwrap().emit_object(&Options::new());
    assert!(matches!(error, Err(Error::Unavailable(_))));
}
