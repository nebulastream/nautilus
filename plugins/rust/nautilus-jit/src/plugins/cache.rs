//! The plugin `cache`: engines that compile equal modules once.
//!
//! ```no_run
//! # use nautilus_jit::prelude::*;
//! # fn main() -> nautilus_jit::Result<()> {
//! let engine = Engine::builder().cached().build()?;
//! let double = || engine.compile_fn(|x: Val<i64>| x * 2);
//! let (first, second) = (double()?, double()?); // one piece of code
//! assert_eq!(engine.cache_counters().unwrap().memory_hits, 1);
//! # Ok(())
//! # }
//! ```
//!
//! Modules are equal if the same functions were built in the same way, with the same addresses and bindings. The caches
//! find a module when it is compiled, so its functions are built each time; an [`Image`](crate::Image) spares that too.
use crate::engine::{Engine, EngineBuilder};
use crate::error::check;
use crate::sys;
use std::mem::MaybeUninit;
use std::path::Path;

/// What the caches of an engine did.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
#[non_exhaustive]
pub struct Counters {
    /// Compiles.
    pub requests: u64,
    /// Modules that share the code of another one.
    pub memory_hits: u64,
    /// Modules whose native code was in the directory.
    pub directory_hits: u64,
    /// Native code that was linked instead of compiled.
    pub payloads_used: u64,
    /// Native code of another build, or for another CPU.
    pub payloads_rejected: u64,
    /// Native code that was written to the directory.
    pub payloads_stored: u64,
    /// Entries that could not be written.
    pub store_failures: u64,
    /// Modules that were dropped to keep the bounds of the memory cache.
    pub memory_evictions: u64,
}

/// With the plugin `cache`.
impl EngineBuilder {
    /// Gives the engine a cache in memory. The options `engine.cache.*` of `docs/options.md` set its bounds.
    pub fn cached(mut self) -> Self {
        self.create = sys::nautilus_engine_create_cached;
        self
    }
    /// Gives the engine caches in memory and in a directory, which keeps the native code of the backend `"mlir"` for
    /// other processes. It is created if it does not exist; one that others can write to is not used, because the
    /// process runs the code in it.
    ///
    /// # Panics
    /// If the path is not UTF-8.
    pub fn cache_directory(self, directory: impl AsRef<Path>) -> Self {
        let directory = directory.as_ref();
        let Some(name) = directory.to_str() else {
            panic!("the cache directory {} is not UTF-8", directory.display());
        };
        self.cached().option("engine.cache.directory", name)
    }
}

/// With the plugin `cache`.
impl Engine {
    /// What the caches did, or `None` for an engine without them.
    pub fn cache_counters(&self) -> Option<Counters> {
        let mut counters = MaybeUninit::uninit();
        // SAFETY: the engine is alive, and the counters are written if there are any
        let counters = unsafe {
            check(sys::nautilus_engine_cache_counters(self.raw(), counters.as_mut_ptr())).ok()?;
            counters.assume_init()
        };
        Some(Counters {
            requests: counters.requests,
            memory_hits: counters.memory_hits,
            directory_hits: counters.directory_hits,
            payloads_used: counters.payloads_used,
            payloads_rejected: counters.payloads_rejected,
            payloads_stored: counters.payloads_stored,
            store_failures: counters.store_failures,
            memory_evictions: counters.memory_evictions,
        })
    }
    /// Empties the cache in memory, if there is one. Executables that share code keep it.
    pub fn clear_cache(&self) {
        // SAFETY: the engine is alive; an engine without a cache is the only error
        let _ = unsafe { sys::nautilus_engine_clear_cache(self.raw()) };
    }
}
