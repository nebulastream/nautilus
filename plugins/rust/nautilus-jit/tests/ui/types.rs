use nautilus_jit::prelude::*;

fn main() {
    let engine = Engine::new().unwrap();
    // two types without a cast
    let _ = engine.compile_fn(|x: Val<i64>, y: Val<i32>| x + y);
    // a staged value is no condition of Rust
    let _ = engine.compile_fn(|x: Val<i64>| if x.lt(3) { x } else { -x });
    // the comparison of Rust would compare the names of the values
    let _ = engine.compile_fn(|x: Val<i64>| if x < Val::from(3) { x } else { -x });
}
