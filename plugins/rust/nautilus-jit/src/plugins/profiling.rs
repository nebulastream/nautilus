//! The plugin `profiling`: hardware counters, and a sampler that knows the names of compiled functions. Linux only.
//!
//! ```no_run
//! # use nautilus_jit::prelude::*;
//! use nautilus_jit::profiling::Counters;
//!
//! # fn main() -> nautilus_jit::Result<()> {
//! # let sum = Engine::new()?.compile_fn(|values: Slice<i64>| values.len())?;
//! let mut counters = Counters::new(&["cycles", "instructions"])?;
//! counters.measure(|| sum.call(&[1, 2, 3]))?;
//! println!("{}", counters.table()?);
//! # Ok(())
//! # }
//! ```
use crate::error::{check, last_error, owned_text, string_ref, text, Result};
use crate::sys;
use std::fmt;
use std::marker::PhantomData;

macro_rules! measuring {
    ($name:ident, $window:ident, $dispose:ident, $available:ident, $reason:ident, $start:ident, $stop:ident,
     $stop_all:ident, $reset:ident) => {
        // SAFETY: threads may start and stop at once, and what reads the results takes `&mut`
        unsafe impl Send for $name {}
        unsafe impl Sync for $name {}
        impl Drop for $name {
            fn drop(&mut self) {
                // SAFETY: it is ours, and no window borrows it
                unsafe { sys::$dispose(self.0) };
            }
        }
        impl $name {
            /// Why it does not measure, or `None` if it does: the system may not have or not permit it, and then the
            /// results are empty.
            pub fn unavailable_reason(&self) -> Option<String> {
                // SAFETY: it is alive, here and below
                unsafe { (!sys::$available(self.0)).then(|| text(sys::$reason(self.0))) }
            }
            /// Measures this thread until the window is dropped. A window in a window does nothing: the inner one ends both.
            #[must_use = "the window ends when it is dropped"]
            pub fn start(&self) -> Result<$window<'_>> {
                check(unsafe { sys::$start(self.0) })?;
                Ok($window(self, PhantomData))
            }
            /// Measures this thread while `f` runs.
            pub fn measure<R>(&self, f: impl FnOnce() -> R) -> R {
                let _window = self.start();
                f()
            }
            /// Discards the results.
            pub fn reset(&mut self) -> Result<()> {
                check(unsafe { sys::$reset(self.0) })
            }
            /// Ends the windows that nobody dropped.
            fn finish(&mut self) -> Result<()> {
                check(unsafe { sys::$stop_all(self.0) })
            }
        }
        /// The time in which a thread is measured.
        #[derive(Debug)]
        pub struct $window<'a>(&'a $name, PhantomData<*const ()>);
        impl Drop for $window<'_> {
            fn drop(&mut self) {
                // the thread is the one that started: a window is not `Send`
                let _ = check(unsafe { sys::$stop(self.0 .0) });
            }
        }
    };
}

/// Counts events of the CPU and the system. Several threads can measure at once; the results are their sums.
pub struct Counters(sys::NautilusCountersRef);
measuring!(
    Counters,
    CounterWindow,
    nautilus_counters_dispose,
    nautilus_counters_available,
    nautilus_counters_unavailable_reason,
    nautilus_counters_start,
    nautilus_counters_stop,
    nautilus_counters_stop_all,
    nautilus_counters_reset
);
impl fmt::Debug for Counters {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Counters({:?})", self.0)
    }
}
impl Counters {
    /// Counters for events such as `"cycles"`, `"instructions"` or `"cache-misses"` (`docs/profiling.md`), or for a default
    /// set if there are none.
    pub fn new(events: &[&str]) -> Result<Self> {
        let names: Vec<_> = events.iter().map(|event| string_ref(event)).collect();
        // SAFETY: the names are copied
        let raw = unsafe { sys::nautilus_counters_create(names.as_ptr(), names.len(), 0) };
        if raw.is_null() {
            return Err(last_error());
        }
        Ok(Counters(raw))
    }
    /// What was counted, by name.
    pub fn results(&mut self) -> Result<Vec<(String, f64)>> {
        self.finish()?;
        let count = unsafe { sys::nautilus_counters_result_count(self.0) };
        (0..count)
            .map(|index| {
                let (mut name, mut value) = (string_ref(""), 0.0);
                check(unsafe { sys::nautilus_counters_result(self.0, index, &mut name, &mut value) })?;
                Ok((unsafe { text(name) }, value))
            })
            .collect()
    }
    /// The results as a table for people.
    pub fn table(&mut self) -> Result<String> {
        self.finish()?;
        owned_text(|out| unsafe { sys::nautilus_counters_table(self.0, out) })
    }
}

/// Where a sample was taken.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Origin {
    /// In compiled code.
    Jit,
    /// In the program or a library.
    Host,
    /// Nobody knows.
    Unresolved,
}
/// A function and the samples in it.
#[derive(Clone, Debug)]
#[non_exhaustive]
pub struct Site {
    /// Its name.
    pub symbol: String,
    /// The samples.
    pub samples: u64,
    /// The percentage of all samples.
    pub share: f64,
    /// Whose code it is.
    pub origin: Origin,
}
/// The form of a [report](Sampler::report).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Report {
    /// A table for people.
    Table,
    /// Comma-separated values.
    Csv,
    /// What `flamegraph.pl` reads.
    FoldedStacks,
    /// A picture, in SVG.
    FlameGraph,
    /// The intermediate representation with the share of each line.
    Source,
}

/// The settings of a [`Sampler`].
#[derive(Clone, Debug, Default)]
#[must_use = "`build` makes the sampler"]
pub struct SamplerBuilder {
    event: String,
    period: u64,
    callchain: bool,
}
impl SamplerBuilder {
    /// The event that is counted: `"cycles"`.
    pub fn event(mut self, event: &str) -> Self {
        event.clone_into(&mut self.event);
        self
    }
    /// The events between two samples.
    pub fn period(mut self, period: u64) -> Self {
        self.period = period;
        self
    }
    /// Records the callers as well, for flame graphs.
    pub fn callchain(mut self, callchain: bool) -> Self {
        self.callchain = callchain;
        self
    }
    /// Makes the sampler.
    pub fn build(self) -> Result<Sampler> {
        let settings = sys::NautilusSamplerSettings {
            event: string_ref(&self.event),
            period: self.period,
            buffer_pages: 0,
            max_threads: 0,
            callchain: self.callchain,
        };
        // SAFETY: the settings are copied
        let raw = unsafe { sys::nautilus_sampler_create(&settings) };
        if raw.is_null() {
            return Err(last_error());
        }
        Ok(Sampler(raw))
    }
}

/// Finds out where time goes, by looking every so many events which function runs. Compiled functions have their names if
/// the engine has the option `perf.sample`.
pub struct Sampler(sys::NautilusSamplerRef);
measuring!(
    Sampler,
    SamplerWindow,
    nautilus_sampler_dispose,
    nautilus_sampler_available,
    nautilus_sampler_unavailable_reason,
    nautilus_sampler_start,
    nautilus_sampler_stop,
    nautilus_sampler_stop_all,
    nautilus_sampler_reset
);
impl fmt::Debug for Sampler {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Sampler({:?})", self.0)
    }
}
impl Sampler {
    /// A sampler with the default settings.
    pub fn new() -> Result<Self> {
        Sampler::builder().build()
    }
    /// A sampler with other settings.
    pub fn builder() -> SamplerBuilder {
        SamplerBuilder::default()
    }
    /// All samples, and those in compiled code.
    pub fn samples(&mut self) -> Result<(u64, u64)> {
        self.finish()?;
        Ok(unsafe {
            (
                sys::nautilus_sampler_total(self.0),
                sys::nautilus_sampler_jit_samples(self.0),
            )
        })
    }
    /// The functions that samples were taken in, the hottest first.
    pub fn sites(&mut self) -> Result<Vec<Site>> {
        self.finish()?;
        let count = unsafe { sys::nautilus_sampler_site_count(self.0) };
        (0..count)
            .map(|index| unsafe {
                let mut site: sys::NautilusSampleSite = std::mem::zeroed();
                check(sys::nautilus_sampler_site(self.0, index, &mut site))?;
                Ok(Site {
                    symbol: text(site.symbol),
                    samples: site.samples,
                    share: site.share,
                    origin: match site.origin as u32 {
                        sys::NAUTILUS_SAMPLE_JIT => Origin::Jit,
                        sys::NAUTILUS_SAMPLE_HOST => Origin::Host,
                        _ => Origin::Unresolved,
                    },
                })
            })
            .collect()
    }
    /// The samples as text.
    pub fn report(&mut self, report: Report) -> Result<String> {
        self.finish()?;
        let report = match report {
            Report::Table => sys::NAUTILUS_SAMPLE_REPORT_TABLE,
            Report::Csv => sys::NAUTILUS_SAMPLE_REPORT_CSV,
            Report::FoldedStacks => sys::NAUTILUS_SAMPLE_REPORT_FOLDED_STACKS,
            Report::FlameGraph => sys::NAUTILUS_SAMPLE_REPORT_FLAME_GRAPH,
            Report::Source => sys::NAUTILUS_SAMPLE_REPORT_SOURCE,
        };
        owned_text(|out| unsafe { sys::nautilus_sampler_report(self.0, report as i32, out) })
    }
}
