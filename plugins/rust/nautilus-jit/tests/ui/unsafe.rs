use nautilus_jit::prelude::*;
use nautilus_jit::{Staged, StagedFunction};

fn main() {
    let engine = Engine::new().unwrap();
    let _ = engine.compile_fn(|p: Ptr<i64>| p.load());
    // the slice has eight times fewer elements of this type
    let _ = engine.compile_fn(|_bytes: SliceMut<u8>| {
        SliceMut::<u64>::parameter(&mut 0).set(7, 1u64);
    });
    let _ = engine.compile_fn(|_bytes: SliceMut<u8>| {
        StagedFunction::build(&|words: SliceMut<u64>| words.set(7, 1u64));
    });
}
