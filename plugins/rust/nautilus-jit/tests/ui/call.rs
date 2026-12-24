use nautilus_jit::prelude::*;

fn main() {
    let engine = Engine::new().unwrap();
    // raw pointers need `unsafe`
    let f = engine.compile_fn(|p: Ptr<i64>| unsafe { p.load() }).unwrap();
    let _ = f.call(std::ptr::null_mut());
    // the arguments are those of the signature
    let f = engine.compile_fn(|values: Slice<i64>| values.len()).unwrap();
    let _ = f.call(&[1.0]);
}
