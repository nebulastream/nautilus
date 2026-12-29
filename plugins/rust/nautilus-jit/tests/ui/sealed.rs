use nautilus_jit::prelude::*;
use nautilus_jit::NativeFn;

/// Compiled code would jump to this address.
#[derive(Clone, Copy)]
struct Anywhere;
impl NativeFn<(i64,)> for Anywhere {
    type Output = i64;
    fn signature() -> String {
        String::new()
    }
    fn raising_shim() -> *const () {
        std::ptr::without_provenance(0xdead0)
    }
    fn plain_shim() -> *const () {
        std::ptr::without_provenance(0xdead0)
    }
}

fn main() {
    let engine = Engine::new().unwrap();
    let _ = engine.compile_fn(|x: Val<i64>| invoke(Anywhere, (x,)));
}
