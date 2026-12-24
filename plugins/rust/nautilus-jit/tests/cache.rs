//! The plugin cache.
#![cfg(feature = "cache")]
use nautilus_jit::prelude::*;
use std::path::PathBuf;

#[test]
fn equal_modules_share_their_code() {
    let engine = Engine::builder().cached().build().unwrap();
    let scale = |factor: i64| engine.compile_fn(move |x: Val<i64>| x * factor).unwrap();
    let (first, second, other) = (scale(3), scale(3), scale(4));
    let counters = engine.cache_counters().unwrap();
    assert_eq!((counters.requests, counters.memory_hits), (3, 1));
    drop(first);
    engine.clear_cache();
    assert_eq!((second.call(5).unwrap(), other.call(5).unwrap()), (15, 20));
    assert_eq!(scale(3).call(7).unwrap(), 21);
    assert_eq!(engine.cache_counters().unwrap().memory_hits, 1);

    let plain = Engine::new().unwrap();
    assert!(plain.cache_counters().is_none());
    plain.clear_cache();
}

#[test]
fn another_engine_finds_native_code() {
    let directory = PathBuf::from(env!("CARGO_TARGET_TMPDIR")).join(format!("cache-{}", std::process::id()));
    let builder = || Engine::builder().backend("mlir").cache_directory(&directory);
    for stored in [1, 0] {
        let Ok(engine) = builder().build() else {
            eprintln!("this library has no MLIR backend");
            return;
        };
        let f = engine.compile_fn(|x: Val<i64>| x * 3 + 1).unwrap();
        assert_eq!(f.call(2).unwrap(), 7);
        let counters = engine.cache_counters().unwrap();
        assert_eq!(counters.store_failures, 0);
        if cfg!(all(target_os = "linux", target_arch = "x86_64")) {
            assert_eq!(
                (counters.payloads_stored, counters.directory_hits),
                (stored, 1 - stored)
            );
        }
    }
    std::fs::remove_dir_all(&directory).unwrap();
}
