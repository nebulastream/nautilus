#![allow(dead_code)]
use nautilus_jit::{Engine, Error};

/// An engine for each backend that the library has.
pub fn engines() -> Vec<Engine> {
    let mut engines = Vec::new();
    for backend in ["asmjit", "tbc", "cpp", "mlir"] {
        match Engine::builder().backend(backend).build() {
            Ok(engine) => engines.push(engine),
            Err(Error::Unavailable(_)) => {}
            Err(error) => panic!("{backend}: {error}"),
        }
    }
    assert!(!engines.is_empty(), "the library has no backend");
    engines
}

/// Runs a test on every backend, and names the one it fails on.
pub fn on_every_backend(test: impl Fn(&Engine)) {
    for engine in engines() {
        println!("backend: {}", engine.backend_name());
        test(&engine);
    }
}
