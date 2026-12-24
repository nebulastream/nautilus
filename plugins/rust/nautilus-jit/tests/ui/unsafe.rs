use nautilus_jit::prelude::*;

fn main() {
    let engine = Engine::new().unwrap();
    let _ = engine.compile_fn(|p: Ptr<i64>| p.load());
}
