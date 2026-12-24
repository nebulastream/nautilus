//! Values, control flow and functions, on every backend.
mod common;
use common::on_every_backend;
use nautilus_jit::prelude::*;
use nautilus_jit::{Error, IndexOutOfBounds, Result};
use std::cell::Cell;

#[test]
fn operators_compute_what_rust_does() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|a: Val<i64>, b: Val<i64>| (a + b) * 3 - a / b + 10 % b + (-a))
            .unwrap();
        for (a, b) in [(7, 2), (-7, 3), (100, -9)] {
            assert_eq!(f.call(a, b).unwrap(), (a + b) * 3 - a / b + 10 % b + (-a));
        }
        let bits = engine
            .compile_fn(|a: Val<u32>, b: Val<u32>| ((a & b) | (a ^ 0xff)) + ((a << 3) >> b) + !b)
            .unwrap();
        let expected = |a: u32, b: u32| ((a & b) | (a ^ 0xff)).wrapping_add((a << 3) >> b).wrapping_add(!b);
        assert_eq!(bits.call(0xdead_beef, 5).unwrap(), expected(0xdead_beef, 5));
        // an arithmetic shift for a signed type
        let shift = engine.compile_fn(|a: Val<i8>| a >> 2).unwrap();
        assert_eq!(shift.call(-100).unwrap(), -100 >> 2);
        let float = engine.compile_fn(|x: Val<f64>| 1.0 / (x * 2.0 - 0.5)).unwrap();
        assert_eq!(float.call(0.75).unwrap(), 1.0);
        let float = engine.compile_fn(|x: Val<f32>, y: Val<f32>| x - y).unwrap();
        assert_eq!(float.call(0.75, 0.5).unwrap(), 0.25);
    });
}

#[test]
fn every_scalar_goes_in_and_out() {
    fn round_trip<T>(engine: &Engine, values: &[T])
    where
        T: nautilus_jit::Castable + PartialEq + std::fmt::Debug,
    {
        let f = engine.compile_fn(|x: Val<T>| x).unwrap();
        let direct = f.direct().unwrap();
        for &value in values {
            assert_eq!(f.call(value).unwrap(), value);
            assert_eq!(direct.call(value), value);
        }
    }
    on_every_backend(|engine| {
        round_trip(engine, &[true, false]);
        round_trip(engine, &[i8::MIN, -1, i8::MAX]);
        round_trip(engine, &[i16::MIN, -1, i16::MAX]);
        round_trip(engine, &[i32::MIN, -1, i32::MAX]);
        round_trip(engine, &[i64::MIN, -1, i64::MAX]);
        round_trip(engine, &[isize::MIN, isize::MAX]);
        round_trip(engine, &[u8::MAX, 0]);
        round_trip(engine, &[u16::MAX, 0]);
        round_trip(engine, &[u32::MAX, 0]);
        round_trip(engine, &[u64::MAX, 0]);
        round_trip(engine, &[usize::MAX, 0]);
        round_trip(engine, &[f32::MIN, 1.5]);
        round_trip(engine, &[f64::MAX, -0.25]);
    });
}

#[test]
fn casts_and_selection() {
    on_every_backend(|engine| {
        let f = engine.compile_fn(|x: Val<f64>| x.cast::<i8>().cast::<i64>()).unwrap();
        for x in [3.9, -3.9, 1e9, -1e9, f64::NAN] {
            assert_eq!(f.call(x).unwrap(), i64::from(x as i8), "{x}");
        }
        let f = engine
            .compile_fn(|x: Val<i64>| x.cast::<u8>().cast::<u32>() + x.gt(5).cast::<u32>())
            .unwrap();
        assert_eq!(f.call(-1).unwrap(), 255);
        assert_eq!(f.call(6).unwrap(), 7);
        let f = engine
            .compile_fn(|x: Val<i32>| x.clamp(-5, 5) * 100 + x.min(3) - x.max(-3))
            .unwrap();
        for x in [-10i32, -4, 0, 4, 10] {
            assert_eq!(f.call(x).unwrap(), x.clamp(-5, 5) * 100 + x.min(3) - x.max(-3));
        }
        let f = engine.compile_fn(|x: Val<i64>| select(x.ge(0), x, -x)).unwrap();
        assert_eq!(f.call(-4).unwrap(), 4);
    });
}

#[test]
fn control_flow() {
    on_every_backend(|engine| {
        let sum_to = engine
            .compile_fn(|n: Val<i64>| {
                let sum = Var::new(0);
                for_(0, n, |i| sum.set(sum + i));
                sum.get()
            })
            .unwrap();
        assert_eq!(sum_to.call(10).unwrap(), 45);

        // break, continue and return, nested
        let f = engine
            .compile_fn(|n: Val<i64>, limit: Val<i64>| {
                let sum = Var::new(0);
                for_(0, n, |i| {
                    if_((i % 3).eq(0), continue_);
                    for_step(0, i, 2, |j| {
                        if_(j.gt(6), break_);
                        sum.set(sum + j);
                    });
                    if_(sum.gt(limit), || return_(-1i64));
                });
                sum.get()
            })
            .unwrap();
        let expected = |n: i64, limit: i64| {
            let mut sum = 0;
            for i in 0..n {
                if i % 3 == 0 {
                    continue;
                }
                for j in (0..i).step_by(2) {
                    if j > 6 {
                        break;
                    }
                    sum += j;
                }
                if sum > limit {
                    return -1;
                }
            }
            sum
        };
        for (n, limit) in [(0, 5), (9, 1000), (30, 1000), (30, 40)] {
            assert_eq!(f.call(n, limit).unwrap(), expected(n, limit), "{n} {limit}");
        }

        let collatz = engine
            .compile_fn(|start: Val<u64>| {
                let (mut x, mut steps) = (Var::new(start), Var::new(0u32));
                steps += 0;
                x += 0;
                while_(
                    || x.ne(1).likely(),
                    || {
                        x.set(if_else((x % 2).eq(0).with_probability(0.5), || x / 2, || x * 3 + 1));
                        steps.set(steps + 1);
                    },
                );
                steps.get()
            })
            .unwrap();
        assert_eq!(collatz.call(27).unwrap(), 111);

        let gcd = engine
            .compile_fn(|a: Val<u32>, b: Val<u32>| {
                let (a, b) = (Var::new(a), Var::new(b));
                loop_(|| {
                    if_(b.eq(0), break_);
                    let rest = a % b;
                    a.set(b);
                    b.set(rest);
                });
                a.get()
            })
            .unwrap();
        assert_eq!(gcd.call(48, 36).unwrap(), 12);
    });
}

#[test]
fn branches_give_values() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|a: Val<i64>, b: Val<i64>| {
                let (low, high) = if_else(a.lt(b), || (a, b), || (b, a));
                let ordered = low.le(high).and(|| (high - low).lt(100)).or(|| low.eq(-1));
                if_else(ordered, || high - low, || Val::from(-1))
            })
            .unwrap();
        assert_eq!(f.call(3, 10).unwrap(), 7);
        assert_eq!(f.call(10, 3).unwrap(), 7);
        assert_eq!(f.call(0, 1000).unwrap(), -1);
        assert_eq!(f.call(-1, 1000).unwrap(), 1001);
    });
}

#[test]
fn get_is_a_copy() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|x: Val<i64>| {
                let state = Var::new(x);
                let before = state.get();
                state.update(|state| state * 10);
                before + state
            })
            .unwrap();
        assert_eq!(f.call(3).unwrap(), 33);
    });
}

#[test]
fn a_host_loop_unrolls() {
    on_every_backend(|engine| {
        let coefficients = [3.0, 2.0, 1.0];
        let polynomial = engine
            .compile_fn(|x: Val<f64>| {
                let mut result = Val::from(0.0);
                for c in coefficients {
                    result = result * x + c;
                }
                result
            })
            .unwrap();
        assert_eq!(polynomial.call(2.0).unwrap(), 17.0);
    });
}

#[test]
fn functions_call_each_other() -> Result<()> {
    on_every_backend(|engine| {
        let mut module = Module::new();
        let even = module.declare::<fn(u64) -> bool>("even").unwrap();
        let odd = module
            .function("odd", |n: Val<u64>| {
                if_else(n.eq(0), || Val::from(false), || even.call(n - 1))
            })
            .unwrap();
        module
            .define(even, |n: Val<u64>| {
                if_else(n.eq(0), || Val::from(true), || odd.call(n - 1))
            })
            .unwrap();
        let add = module
            .internal_function("add", |a: Val<i64>, b: Val<i64>| a + b)
            .unwrap();
        let sum = module
            .function("sum", |values: Slice<i64>| {
                let sum = Var::new(0);
                values.for_each(|value| sum.set(add.call(sum, value)));
                sum.get()
            })
            .unwrap();
        let twice = module
            .function("twice", |values: Slice<i64>| sum.call(values) + sum.call(values))
            .unwrap();

        let executable = engine.compile(&module).unwrap();
        assert!(executable.function(&even).call(10).unwrap());
        assert!(!executable.function(&odd).call(10).unwrap());
        assert_eq!(executable.function(&twice).call(&[1, 2, 3]).unwrap(), 12);
        assert_eq!(executable.function_names(), ["even", "odd", "sum", "twice"]);
        assert_eq!(executable.function(&sum).name(), "sum");
    });
    Ok(())
}

#[test]
fn a_function_is_found_by_name_and_signature() {
    let engine = Engine::new().unwrap();
    let mut module = Module::new();
    module
        .function("f", |values: Slice<i64>, x: Val<i64>| values.len().cast::<i64>() + x)
        .unwrap();
    let executable = engine.compile(&module).unwrap();
    let f = executable.find::<fn(Slice<i64>, i64) -> i64>("f").unwrap();
    assert_eq!(f.call(&[1, 2], 3).unwrap(), 5);
    // the same machine types are not enough
    for error in [
        executable.find::<fn(*const i64, usize, i64) -> i64>("f").map(drop),
        executable.find::<fn(Slice<f64>, i64) -> i64>("f").map(drop),
        executable.find::<fn(i64) -> i64>("f").map(drop),
    ] {
        assert!(matches!(error, Err(Error::Signature { .. })), "{error:?}");
    }
    assert!(matches!(executable.find::<fn()>("g"), Err(Error::NotFound(_))));
}

#[test]
fn twelve_parameters() {
    on_every_backend(|engine| {
        type V = Val<i64>;
        let f = engine
            .compile_fn(
                |a: V, b: V, c: V, d: V, e: V, f: V, g: V, h: V, i: V, j: V, k: V, l: V| {
                    a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6 + g * 7 + h * 8 + i * 9 + j * 10 + k * 11 + l * 12
                },
            )
            .unwrap();
        assert_eq!(f.call(1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1).unwrap(), 78);
        assert_eq!(f.direct().unwrap().call(12, 11, 10, 9, 8, 7, 6, 5, 4, 3, 2, 1), 364);
        let unit = engine.compile_fn(|| ()).unwrap();
        unit.call().unwrap();
        unit.direct().unwrap().call();
    });
}

#[test]
fn slices_check_their_bounds() {
    on_every_backend(|engine| {
        let get = engine
            .compile_fn(|values: Slice<i32>, i: Val<usize>| values.get(i))
            .unwrap();
        assert_eq!(get.call(&[5, 6, 7], 2).unwrap(), 7);
        for index in [3, usize::MAX] {
            let Err(Error::Exception(exception)) = get.call(&[5, 6, 7], index) else {
                panic!("no exception")
            };
            assert_eq!(exception.downcast_ref(), Some(&IndexOutOfBounds { index, length: 3 }));
            assert!(!exception.is_panic());
        }
        assert!(matches!(get.direct(), Err(Error::MayThrow(_))));

        let reverse = engine
            .compile_fn(|values: SliceMut<i16>| {
                let half = values.len() / 2;
                for_(0, half, |i| {
                    let other = values.len() - i - 1;
                    let saved = values.get(i);
                    values.set(i, values.get(other));
                    values.set(other, saved);
                });
            })
            .unwrap();
        let mut values = [1, 2, 3, 4, 5];
        reverse.call(&mut values).unwrap();
        assert_eq!(values, [5, 4, 3, 2, 1]);

        // no checks, so that it can be called directly
        let scale = engine
            .compile_fn(|values: SliceMut<f64>, by: Val<f64>| values.map_in_place(|x| x * by))
            .unwrap();
        let mut values = [1.0, 2.0];
        scale.direct().unwrap().call(&mut values, 3.0);
        assert_eq!(values, [3.0, 6.0]);
        assert_eq!(get.call(&[1], 0).unwrap(), 1);
    });
}

#[test]
fn a_slice_beyond_the_registers_has_no_direct_call() {
    let engine = Engine::new().unwrap();
    let f = engine
        .compile_fn(
            |a: Val<i64>, b: Val<i64>, c: Val<i64>, d: Slice<i64>, e: Slice<i64>, f: Slice<i64>, g: Slice<i64>| {
                a + b * 10 + c * 100 + (d.len() + e.len() * 10 + f.len() * 100 + g.len() * 1000).cast::<i64>() * 1000
            },
        )
        .unwrap();
    assert!(matches!(f.direct(), Err(Error::Unavailable(_))));
    assert_eq!(f.call(1, 2, 3, &[0], &[0, 0], &[], &[0, 0, 0]).unwrap(), 3_021_321);
}

#[derive(Clone, Copy)]
struct Row {
    #[allow(dead_code)]
    key: i64,
    price: f64,
    position: (i32, u8),
}

#[test]
fn memory() {
    on_every_backend(|engine| {
        let rows = [
            Row {
                key: 1,
                price: 1.5,
                position: (3, 4),
            },
            Row {
                key: 2,
                price: 2.5,
                position: (5, 6),
            },
        ];
        // SAFETY: `at` checks the index
        let total = engine
            .compile_fn(|rows: Slice<Row>| {
                let total = Var::new(0.0);
                for_(0, rows.len(), |i| unsafe {
                    let row = rows.at(i);
                    let position = field!(row, Row.position.1).load();
                    total.set(total + field!(row, Row.price).load() * position.cast::<f64>());
                });
                total.get()
            })
            .unwrap();
        assert_eq!(total.call(&rows).unwrap(), 21.0);

        let raise_prices = engine
            .compile_fn(|rows: SliceMut<Row>| {
                for_(0, rows.len(), |i| unsafe {
                    let price = field!(rows.at(i), Row.price);
                    price.store(price.load() + 1.0);
                });
            })
            .unwrap();
        let mut rows = rows;
        raise_prices.call(&mut rows).unwrap();
        assert_eq!(rows.map(|row| row.price), [2.5, 3.5]);

        // raw pointers, a stack array and a table
        let f = engine
            .compile_fn(|source: ConstPtr<u8>, count: Val<i64>, histogram: Ptr<u32>| unsafe {
                let small = stack_array::<u32>(4);
                for_(0, 4, |i: Val<isize>| small.at(i).store(0));
                let class = constant_slice(&[0u8, 1, 1, 2, 3, 3, 3, 0]);
                for_(0, count, |i| {
                    let bucket = small.at(class.get(source.at(i.cast()).load().cast::<usize>() & 7).cast());
                    bucket.store(bucket.load() + 1);
                });
                for_(0, 4, |i: Val<isize>| histogram.at(i).store(small.at(i).load()));
                source.is_null()
            })
            .unwrap();
        let (source, mut histogram) = ([0u8, 1, 2, 3, 4, 5, 6, 7, 8], [9u32; 4]);
        let null = unsafe { f.call_unchecked(source.as_ptr(), source.len() as i64, histogram.as_mut_ptr()) };
        assert!(!null.unwrap());
        assert_eq!(histogram, [3, 2, 1, 3]);
    });
}

#[test]
fn a_division_by_zero_is_an_error() {
    on_every_backend(|engine| {
        let f = engine.compile_fn(|a: Val<i64>, b: Val<i64>| a / b).unwrap();
        assert_eq!(f.call(7, 2).unwrap(), 3);
        assert!(matches!(f.call(7, 0), Err(Error::Exception(_))));
        assert!(matches!(f.call(i64::MIN, -1), Err(Error::Exception(_))));
        assert!(matches!(f.direct(), Err(Error::MayThrow(_))));
        // with a constant there is nothing that could throw
        assert_eq!(
            engine
                .compile_fn(|a: Val<i64>| a / 4)
                .unwrap()
                .direct()
                .unwrap()
                .call(9),
            2
        );
    });
}

#[test]
fn a_mistake_is_reported_with_its_place() {
    let engine = Engine::new().unwrap();
    // a value that is used after the loop it was made in
    let error = engine.compile_fn(|n: Val<i64>| {
        let last = Cell::new(n);
        for_(0, n, |i| last.set(i * 2));
        last.get() + 1 // here
    });
    let line = line!() - 2;
    let Err(Error::Build {
        function,
        message,
        at: Some(at),
    }) = error
    else {
        panic!("{error:?}")
    };
    assert_eq!(
        (function.as_str(), at.line(), at.file()),
        ("execute", line, file!()),
        "{message}"
    );

    // a function of another module
    let mut other = Module::new();
    let foreign = other.function("foreign", |x: Val<i64>| x).unwrap();
    let mut module = Module::new();
    let error = module.function("f", |x: Val<i64>| foreign.call(x));
    assert!(
        matches!(&error, Err(Error::Build { message, .. }) if message.contains("another module")),
        "{error:?}"
    );
    assert!(engine.compile(&module).is_err());

    // a value of a function that is not being built any more
    let leaked = Cell::new(None);
    engine
        .compile_fn(|x: Val<i64>| {
            leaked.set(Some(x));
            x
        })
        .unwrap();
    let error = engine.compile_fn(|x: Val<i64>| x + leaked.get().unwrap());
    assert!(matches!(error, Err(Error::Build { .. })), "{error:?}");

    // a name twice, and a break without a loop
    assert!(module.function("f", |x: Val<i64>| x).is_err());
    assert!(engine.compile_fn(|_: Val<i64>| break_()).is_err());
}

#[test]
fn a_panic_while_building_leaves_no_trace() {
    let engine = Engine::new().unwrap();
    let mut module = Module::new();
    let result = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
        module.function("f", |x: Val<i64>| {
            if x.raw_type_is_i64() {
                panic!("while building")
            } else {
                x
            }
        })
    }));
    assert!(result.is_err());
    assert!(engine.compile(&module).is_err(), "the function is not finished");
    assert_eq!(engine.compile_fn(|x: Val<i64>| x + 1).unwrap().call(1).unwrap(), 2);
    let outside = std::panic::catch_unwind(|| Val::from(1i64)).unwrap_err();
    let message = outside.downcast_ref::<String>().unwrap();
    assert!(
        message.contains("outside of a function") && message.contains(file!()),
        "{message}"
    );
}

trait AlwaysTrue: Copy {
    /// Not known to the compiler, which would warn about the code behind the panic.
    fn raw_type_is_i64(self) -> bool {
        std::hint::black_box(true)
    }
}
impl AlwaysTrue for Val<i64> {}

#[test]
fn threads_share_what_is_compiled() {
    let engine = Engine::new().unwrap();
    let shared = engine.compile_fn(|x: Val<i64>| x * 2).unwrap();
    std::thread::scope(|scope| {
        for t in 0..4 {
            let (engine, shared) = (&engine, &shared);
            scope.spawn(move || {
                for i in 0..5 {
                    let own = engine.compile_fn(|x: Val<i64>| x * t).unwrap();
                    assert_eq!(own.call(i).unwrap() + shared.call(i).unwrap(), i * t + i * 2);
                }
            });
        }
    });
    // the function needs neither the engine nor the module
    drop(engine);
    assert_eq!(shared.call(4).unwrap(), 8);
}
