//! Calls of Rust functions from compiled code.
mod common;
use common::on_every_backend;
use nautilus_jit::prelude::*;
use nautilus_jit::{invoke_with, native, Error, Guarantees};
use std::cell::Cell;
use std::fmt;

#[derive(Debug, PartialEq)]
struct PriceError(i64);
impl fmt::Display for PriceError {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "no price for {}", self.0)
    }
}
impl std::error::Error for PriceError {}

thread_local!(static CALLS: Cell<i64> = const { Cell::new(0) });

fn price(key: i64) -> Result<i64, PriceError> {
    CALLS.set(CALLS.get() + 1);
    if key < 0 {
        Err(PriceError(key))
    } else {
        Ok(key * 10)
    }
}

#[test]
fn an_error_leaves_the_function() {
    on_every_backend(|engine| {
        let total = engine
            .compile_fn(|keys: Slice<i64>| {
                let sum = Var::new(0);
                keys.for_each(|key| sum.set(sum + invoke(price, (key,))));
                sum.get()
            })
            .unwrap();
        assert_eq!(total.call(&[1, 2, 3]).unwrap(), 60);
        CALLS.set(0);
        let Err(Error::Exception(exception)) = total.call(&[1, -2, 3]) else {
            panic!("no exception")
        };
        assert_eq!(exception.downcast_ref(), Some(&PriceError(-2)));
        assert_eq!(exception.to_string(), "no price for -2");
        assert_eq!(CALLS.get(), 2, "nothing runs behind the error");
        assert_eq!(total.call(&[4]).unwrap(), 40);
        assert!(matches!(total.direct(), Err(Error::MayThrow(_))));
    });
}

#[test]
fn a_panic_becomes_an_error() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|x: Val<i32>| {
                invoke(
                    |x: i32| {
                        assert!(x != 3, "{x} is unlucky");
                        x + 1
                    },
                    (x,),
                )
            })
            .unwrap();
        assert_eq!(f.call(1).unwrap(), 2);
        let Err(Error::Exception(exception)) = f.call(3) else {
            panic!("no exception")
        };
        assert!(exception.is_panic());
        assert_eq!(exception.to_string(), "panicked: 3 is unlucky");
        assert_eq!(
            exception.into_panic().unwrap().downcast_ref::<String>().unwrap(),
            "3 is unlucky"
        );
        // a division by zero does not take the cause of an earlier error for its own
        let division = engine.compile_fn(|x: Val<i32>| 1 / x).unwrap();
        let Err(Error::Exception(exception)) = division.call(0) else {
            panic!("no exception")
        };
        assert!(!exception.is_panic());
    });
}

#[test]
fn errors_pass_nested_calls() {
    type Inner = Function<fn(i64) -> i64>;
    thread_local!(static INNER: Cell<Option<Inner>> = const { Cell::new(None) });
    fn call_inner(x: i64) -> Result<i64, Error> {
        let inner = INNER.take().unwrap();
        let result = inner.call(x);
        INNER.set(Some(inner));
        result
    }
    on_every_backend(|engine| {
        INNER.set(Some(engine.compile_fn(|x: Val<i64>| invoke(price, (x,))).unwrap()));
        let outer = engine.compile_fn(|x: Val<i64>| invoke(call_inner, (x,)) + 1).unwrap();
        assert_eq!(outer.call(5).unwrap(), 51);
        let Err(Error::Exception(exception)) = outer.call(-5) else {
            panic!("no exception")
        };
        let Some(Error::Exception(inner)) = exception.downcast_ref() else {
            panic!("{exception:?}")
        };
        assert_eq!(inner.downcast_ref(), Some(&PriceError(-5)));
    });
}

#[test]
fn a_function_that_cannot_throw_is_called_directly() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|a: Val<f64>, b: Val<bool>, c: Val<u8>| {
                invoke_no_throw(
                    |a: f64, b: bool, c: u8| if b { a * f64::from(c) } else { -a },
                    (a, b, c),
                )
            })
            .unwrap();
        let f = f.direct().unwrap();
        assert_eq!(f.call(1.5, true, 4), 6.0);
        assert_eq!(f.call(1.5, false, 4), -1.5);
    });
}

#[test]
fn a_pure_function_is_called_once() {
    fn square(x: i64) -> i64 {
        CALLS.set(CALLS.get() + 1);
        x * x
    }
    on_every_backend(|engine| {
        // SAFETY: the count is for this test only; losing calls is what it is about
        let f = engine
            .compile_fn(|x: Val<i64>| unsafe {
                invoke_with(Guarantees::PURE, square, (x,)) + invoke_with(Guarantees::PURE, square, (x,))
            })
            .unwrap();
        CALLS.set(0);
        assert_eq!(f.call(3).unwrap(), 18);
        assert_eq!(CALLS.get(), 1);
    });
}

#[test]
fn state_goes_through_a_pointer() {
    on_every_backend(|engine| {
        unsafe fn push(list: *mut Vec<i64>, value: i64) {
            unsafe { (*list).push(value) }
        }
        let f = engine
            .compile_fn(|list: Ptr<Vec<i64>>, n: Val<i64>| {
                // SAFETY: the caller of the compiled function passes a list
                for_(0, n, |i| {
                    invoke(
                        |list: *mut Vec<i64>, value: i64| unsafe { push(list, value) },
                        (list, i * i),
                    )
                });
            })
            .unwrap();
        let mut list = vec![];
        unsafe { f.call_unchecked(&mut list, 4) }.unwrap();
        assert_eq!(list, [0, 1, 4, 9]);
    });
}

#[test]
fn compiled_functions_are_callbacks() {
    extern "C" fn apply(callback: extern "C" fn(i64) -> i64, x: i64) -> i64 {
        callback(callback(x))
    }
    on_every_backend(|engine| {
        let mut module = Module::new();
        let triple = module.function("triple", |x: Val<i64>| x * 3).unwrap();
        // SAFETY: the signature of `apply`
        let apply = unsafe { native::<fn(*const (), i64) -> i64>(apply as *const ()) };
        let f = module
            .function("f", |x: Val<i64>| apply.call(triple.address(), x))
            .unwrap();
        assert_eq!(engine.compile(&module).unwrap().function(&f).call(2).unwrap(), 18);
    });
}
