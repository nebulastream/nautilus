//! Counters and the sampler. The machine may not permit them; then all of it works and the results are empty.
#![cfg(feature = "profiling")]
use nautilus_jit::prelude::*;
use nautilus_jit::profiling::{Counters, Origin, Report, Sampler};

fn work(engine: &Engine) -> Function<fn(i64) -> i64> {
    let mut module = Module::new();
    let work = module.function("busy_work", |n: Val<i64>| {
        let x = Var::new(1);
        for_(0, n, |i| x.set((x * 31 + i) ^ (x >> 7)));
        x.get()
    });
    engine.compile(&module).unwrap().function(&work.unwrap())
}

#[test]
fn counters() {
    let f = work(&Engine::new().unwrap());
    let mut counters = Counters::new(&["instructions", "task-clock"]).unwrap();
    let reason = counters.unavailable_reason();
    println!("counters: {reason:?}");
    counters.measure(|| f.call(1_000_000)).unwrap();
    std::thread::scope(|scope| {
        for _ in 0..2 {
            scope.spawn(|| {
                let _window = counters.start().unwrap();
                f.call(1_000_000).unwrap()
            });
        }
    });
    let results = counters.results().unwrap();
    println!("{results:?}\n{}", counters.table().unwrap());
    let instructions = results.iter().find(|(name, _)| name == "instructions");
    if let (None, Some((_, count))) = (reason, instructions) {
        assert!(*count > 3e6, "{count}");
    }
    counters.reset().unwrap();
    assert!(Counters::new(&["no such event"]).map_or(true, |counters| counters.unavailable_reason().is_some()));
}

#[test]
fn sampler() {
    // it writes the source of the compiled code to the working directory
    std::env::set_current_dir(env!("CARGO_TARGET_TMPDIR")).unwrap();
    let f = work(&Engine::builder().option("perf.sample", true).build().unwrap());
    let mut sampler = Sampler::builder().period(100_000).callchain(true).build().unwrap();
    let reason = sampler.unavailable_reason();
    println!("sampler: {reason:?}");
    sampler.measure(|| f.call(20_000_000)).unwrap();
    let (all, jit) = sampler.samples().unwrap();
    let sites = sampler.sites().unwrap();
    println!("{all} {jit} {sites:?}");
    assert!(jit <= all);
    if reason.is_none() && all > 0 {
        assert!(
            sites
                .iter()
                .any(|site| site.origin == Origin::Jit && site.symbol.contains("busy_work")),
            "{sites:?}"
        );
    }
    for report in [
        Report::Table,
        Report::Csv,
        Report::FoldedStacks,
        Report::FlameGraph,
        Report::Source,
    ] {
        sampler.report(report).unwrap();
    }
    sampler.reset().unwrap();
}
