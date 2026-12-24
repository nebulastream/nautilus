//! Code that is compiled again for what its profiles have seen, on every backend.
#![cfg(feature = "specialization")]
mod common;
use common::on_every_backend;
use nautilus_jit::prelude::*;
use nautilus_jit::specialization::{
    Assumption, BranchProfile, ConditionProfile, Mode, RangeProfile, Specialization, SpecializedFunction, ValueProfile,
};
use nautilus_jit::Error;
use std::sync::atomic::{AtomicU32, Ordering};
use std::sync::{Arc, Mutex};

/// Versions are compiled when a test asks for it.
fn manual() -> Specialization {
    Specialization::new().automatic(false).background(false)
}

fn operate(code: Val<i32>, x: Val<i64>) -> Val<i64> {
    if_else(code.eq(0), || x + 1, || if_else(code.eq(1), || x * 2, || -x))
}
fn expected(code: i32, x: i64) -> i64 {
    match code {
        0 => x + 1,
        1 => x * 2,
        _ => -x,
    }
}

#[test]
fn one_value() {
    on_every_backend(|engine| {
        let profile = ValueProfile::<i32>::new();
        let f = manual()
            .compile_fn(engine, move |code: Val<i32>, x: Val<i64>| {
                profile.speculate(code, |code| operate(code, x))
            })
            .unwrap();
        assert_eq!(f.module().mode(), Mode::Profile);
        for x in 0..10 {
            assert_eq!(f.call(1, x).unwrap(), 2 * x);
        }
        f.module().specialize().unwrap();
        assert_eq!((f.module().mode(), f.module().specializations()), (Mode::Speculate, 1));
        assert_eq!(f.call(1, 21).unwrap(), 42);
        assert_eq!(f.module().deoptimizations(), 0);
        let explained = f.module().explain().unwrap();
        assert!(
            explained.contains("value is 1") && explained.contains("speculation.rs"),
            "{explained}"
        );
        // another value: the guard fails, and the result is right
        for code in [0, 2] {
            assert_eq!(f.call(code, 7).unwrap(), expected(code, 7));
        }
        assert_eq!(f.module().deoptimizations(), 2);
        f.module().specialize().unwrap();
        for code in 0..3 {
            assert_eq!(f.call(code, 7).unwrap(), expected(code, 7));
        }
        // no guard any more
        assert_eq!(f.module().deoptimizations(), 2);
        // SAFETY: nobody is calling
        assert_eq!(unsafe { f.module().release_replaced() }, 2);
        assert_eq!(f.call(1, 4).unwrap(), 8);
    });
}

#[test]
fn some_values() {
    on_every_backend(|engine| {
        let profile = ValueProfile::<i32>::new();
        let built = Arc::new(Mutex::new(Vec::new()));
        let constants = built.clone();
        let f = manual()
            .compile_fn(engine, move |code: Val<i32>, x: Val<i64>| {
                let constant = |c: i32| {
                    constants.lock().unwrap().push(c);
                    match c {
                        0 => x + 1,
                        1 => x * 2,
                        _ => -x,
                    }
                };
                profile.dispatch(code, constant, |code| operate(code, x))
            })
            .unwrap();
        for code in [-1, 1, 1] {
            assert_eq!(f.call(code, 5).unwrap(), expected(code, 5));
        }
        assert_eq!(*built.lock().unwrap(), []);
        f.module().specialize().unwrap();
        assert_eq!(*built.lock().unwrap(), [1, -1]);
        for code in [-1, 1] {
            assert_eq!(f.call(code, 5).unwrap(), expected(code, 5));
        }
        assert_eq!(f.module().deoptimizations(), 0);
        assert_eq!(f.call(0, 5).unwrap(), 6);
        assert_eq!(f.module().deoptimizations(), 1);
    });
}

#[test]
fn ranges() {
    on_every_backend(|engine| {
        fn check<T>(engine: &Engine, seen: &[T], other: &[T])
        where
            T: nautilus_jit::Integer + nautilus_jit::Castable + std::ops::Rem<Output = T> + std::fmt::Debug,
            T: From<u8> + PartialEq,
        {
            let profile = RangeProfile::<T>::new();
            let f: SpecializedFunction<fn(T) -> T> = manual()
                .compile_fn(engine, move |x: Val<T>| profile.speculate(x, |x| x % T::from(7u8)))
                .unwrap();
            let check = |values: &[T]| {
                for &x in values {
                    // SAFETY: a number
                    assert_eq!(unsafe { f.call_unchecked(x) }.unwrap(), x % T::from(7u8), "{x:?}");
                }
            };
            check(seen);
            f.module().specialize().unwrap();
            check(seen);
            assert_eq!(f.module().deoptimizations(), 0);
            check(other);
            assert_eq!(
                f.module().deoptimizations(),
                other.len() as u64,
                "{seen:?} {other:?}\n{}",
                f.module().explain().unwrap()
            );
        }
        check::<i32>(engine, &[-3, 5, 100], &[-1000, i32::MAX, i32::MIN]);
        check::<i64>(engine, &[1, 5, 100], &[0, -1, i64::MAX, i64::MIN]);
        check::<u8>(engine, &[0, 5], &[200, 255]);
        check::<u64>(engine, &[u64::MAX, u64::MAX - 5], &[0]);
        check::<u64>(engine, &[3, u64::MAX - 5], &[0]);
    });
}

#[test]
fn conditions_and_branches() {
    on_every_backend(|engine| {
        for negative in [false, true] {
            let (sign, large) = (ConditionProfile::new(), BranchProfile::new());
            let f = manual()
                .compile_fn(engine, move |x: Val<i64>| {
                    let result = Var::new(0);
                    sign.if_(x.lt(0), || result.set(result + 1));
                    if_(x.gt(1000), || {
                        large.enter();
                        result.set(result + 10);
                    });
                    sign.if_else(x.lt(0), || result - x, || result + x)
                })
                .unwrap();
            let check = |x: i64| {
                let extra = i64::from(x < 0) + 10 * i64::from(x > 1000);
                assert_eq!(f.call(x).unwrap(), extra + x.abs(), "{x}");
            };
            let usual = if negative { -5 } else { 5 };
            (0..5).for_each(|_| check(usual));
            f.module().specialize().unwrap();
            check(usual);
            assert_eq!(f.module().deoptimizations(), 0);
            check(-usual);
            assert_eq!(f.module().deoptimizations(), 2);
            check(2000);
            assert_eq!(f.module().deoptimizations(), if negative { 5 } else { 3 });
            f.module().specialize().unwrap();
            [usual, -usual, 2000].into_iter().for_each(check);
            assert_eq!(f.module().deoptimizations(), if negative { 5 } else { 3 });
        }
    });
}

#[test]
fn assumptions_end() {
    on_every_backend(|engine| {
        let assumption = Assumption::new();
        let body = {
            let assumption = assumption.clone();
            move |x: Val<i64>| assumption.if_valid(|| x + 1, || x - 1)
        };
        let f = manual().compile_fn(engine, body.clone()).unwrap();
        let plain = engine.compile_fn(body).unwrap();
        f.module().specialize().unwrap();
        assert_eq!((f.call(1).unwrap(), plain.call(1).unwrap()), (2, 2));
        assert!(assumption.is_valid());
        assumption.invalidate();
        assert_eq!((f.call(1).unwrap(), plain.call(1).unwrap()), (0, 0));
        assert_eq!(f.module().deoptimizations(), 1);
        f.module().specialize().unwrap();
        assert_eq!(f.call(1).unwrap(), 0);
        assert_eq!(f.module().deoptimizations(), 1);
        // the code keeps the memory of its profiles
        drop(assumption);
        assert_eq!((f.call(1).unwrap(), plain.call(1).unwrap()), (0, 0));
    });
}

#[test]
fn it_happens_by_itself_and_with_several_threads() {
    let engine = Engine::new().unwrap();
    let events = Arc::new(Mutex::new(Vec::new()));
    let (profile, seen) = (ValueProfile::<i32>::new(), events.clone());
    let f = Specialization::new()
        .name("by itself")
        .warmup_calls(100)
        .deoptimization_threshold(10)
        .listener(move |event| seen.lock().unwrap().push((event.mode, event.error.clone())))
        .compile_fn(&engine, move |code: Val<i32>, x: Val<i64>| {
            profile.speculate(code, |code| operate(code, x))
        })
        .unwrap();
    for code in [1, 2] {
        std::thread::scope(|scope| {
            for _ in 0..4 {
                let f = f.clone();
                scope.spawn(move || (0..1000).for_each(|x| assert_eq!(f.call(code, x).unwrap(), expected(code, x))));
            }
        });
        assert!(f.module().wait(None));
    }
    assert!(f.module().specializations() >= 1, "{:?}", f.module());
    let events = events.lock().unwrap();
    assert!(events.contains(&(Mode::Speculate, None)), "{events:?}");
    assert!(events.iter().all(|(_, error)| error.is_none()), "{events:?}");
}

#[test]
fn modules_and_their_errors() {
    let engine = Engine::new().unwrap();
    let module = manual()
        .compile(&engine, |module| {
            let twice = module.internal_function("twice", |x: Val<i64>| x * 2)?;
            module.function("f", move |x: Val<i64>| twice.call(x) + 1)?;
            module.function("g", move |x: Val<i64>| twice.call(x) - 1)?;
            Ok(())
        })
        .unwrap();
    let f = module.function::<fn(i64) -> i64>("f").unwrap();
    let g = module.function::<fn(i64) -> i64>("g").unwrap();
    assert_eq!((f.call(4).unwrap(), g.call(4).unwrap()), (9, 7));
    assert!(matches!(
        module.function::<fn(i32) -> i64>("f"),
        Err(Error::Signature { .. })
    ));
    assert!(matches!(
        module.function::<fn(i64) -> i64>("twice"),
        Err(Error::NotFound(_))
    ));

    // the error of the first version is that of the builder
    let error = manual().compile(&engine, |module| {
        module.function("f", |x: Val<i64>| {
            break_();
            x
        })?;
        Ok(())
    });
    assert!(
        matches!(&error, Err(Error::Build { function, .. }) if function == "f"),
        "{error:?}"
    );
    let error = manual().compile(&engine, |_| panic!("no way")).unwrap_err();
    assert!(error.to_string().contains("no way"), "{error}");

    // later versions must have the functions of the first
    let versions = AtomicU32::new(0);
    let changing = manual()
        .compile(&engine, move |module| match versions.fetch_add(1, Ordering::Relaxed) {
            0 => module.function("f", |x: Val<i64>| x).map(drop),
            1 => module.function("f", |x: Val<u64>| x).map(drop),
            _ => module.function("g", |x: Val<i64>| x).map(drop),
        })
        .unwrap();
    let f = changing.function::<fn(i64) -> i64>("f").unwrap();
    for _ in 0..2 {
        let error = changing.specialize();
        assert!(error.is_err(), "{error:?}");
        assert_eq!(f.call(-3).unwrap(), -3);
    }
}

#[test]
fn profiles_do_nothing_elsewhere() {
    let engine = Engine::new().unwrap();
    let (value, range, branch) = (
        ValueProfile::<i64>::new(),
        RangeProfile::<i64>::new(),
        BranchProfile::new(),
    );
    let f = engine
        .compile_fn(|x: Val<i64>| {
            branch.enter();
            value.speculate(x, |x| range.speculate(x, |x| x + 1))
        })
        .unwrap();
    drop((value, range, branch));
    assert_eq!(f.call(1).unwrap(), 2);
}
