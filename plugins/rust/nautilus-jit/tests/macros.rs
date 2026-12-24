//! Staged functions in the syntax of ordinary ones. Each is compared with the same text without the attribute.
#![cfg(feature = "macros")]
mod common;
use common::on_every_backend;
use nautilus_jit::prelude::*;
use nautilus_jit::{function, Error};

/// The same function twice: `staged::$name` and `host::$name`.
macro_rules! both {
    ($($(#[$attribute:meta])* fn $name:ident $arguments:tt -> $result:ty $body:block)*) => {
        #[allow(clippy::all)]
        mod staged {
            #[allow(unused_imports)]
            use super::*;
            $($(#[$attribute])* #[function] pub fn $name $arguments -> $result $body)*
        }
        #[allow(clippy::all)]
        mod host {
            $($(#[$attribute])* pub fn $name $arguments -> $result $body)*
        }
    };
}

both! {
    fn gcd(mut a: u32, mut b: u32) -> u32 {
        while b != 0 {
            let rest = a % b;
            a = b;
            b = rest;
        }
        a
    }
    fn count_primes(n: u64) -> u32 {
        let mut count = 0;
        for i in 2..n {
            let mut prime = true;
            let mut d = 2;
            loop {
                if d * d > i {
                    break;
                }
                if i % d == 0 {
                    prime = false;
                    break;
                }
                d += 1;
            }
            if !prime {
                continue;
            }
            count += 1;
        }
        count
    }
    fn classify(x: i64) -> i32 {
        if x < 0 {
            return -1;
        }
        let small = if x < 10 && x != 5 { 1 } else if 100 <= x || x == 50 { 3 } else { 2 };
        if small == 2 {
            return 20;
        } else {
            small as i32 * 7
        }
    }
    #[rustfmt::skip]
    fn bits(mut x: u64) -> u64 {
        x ^= x >> 33;
        x &= 0xffff_ffff;
        x |= 1 << 40;
        x <<= 1;
        x -= 1;
        x >>= 2;
        x /= 3;
        x %= 1000;
        x * 2
    }
    fn casts(x: f64) -> i64 {
        let whole = x as i32;
        let byte: u8 = whole as u8;
        let mut total: i64 = byte as i64;
        total += whole as i64;
        total
    }
    fn arms(a: i64, b: i64) -> i64 {
        let (low, high) = if a < b { (a, b) } else { (b, a) };
        let (mut x, mut y) = (low, high);
        x += 1;
        y *= x;
        let x = x + y;
        { let mut x = 3; x += 1; y += x; }
        x + y
    }
    fn steps(n: i64) -> i64 {
        let mut sum = 0;
        for i in (0..n).step_by(3) {
            sum = sum * 3 + i;
        }
        return sum;
    }
    fn value_or_leave(x: i64) -> i64 {
        let y = if x > 5 { x - 5 } else { return -x; };
        let z = if y > 10 { return y; } else { y * 2 };
        z + 1
    }
}

#[test]
fn it_is_what_rust_computes() {
    on_every_backend(|engine| {
        let gcd = engine.compile_fn(staged::gcd).unwrap();
        assert_eq!(gcd.call(48, 36).unwrap(), host::gcd(48, 36));
        let primes = engine.compile_fn(staged::count_primes).unwrap();
        assert_eq!(primes.call(200).unwrap(), host::count_primes(200));
        let classify = engine.compile_fn(staged::classify).unwrap();
        for x in [-5, 0, 5, 9, 10, 50, 99, 100, 1000] {
            assert_eq!(classify.call(x).unwrap(), host::classify(x), "{x}");
        }
        let bits = engine.compile_fn(staged::bits).unwrap();
        assert_eq!(bits.call(0xdead_beef_1234).unwrap(), host::bits(0xdead_beef_1234));
        let casts = engine.compile_fn(staged::casts).unwrap();
        for x in [-1.5, 300.7, 1e12] {
            assert_eq!(casts.call(x).unwrap(), host::casts(x), "{x}");
        }
        let arms = engine.compile_fn(staged::arms).unwrap();
        assert_eq!(arms.call(3, 9).unwrap(), host::arms(3, 9));
        assert_eq!(arms.call(9, 4).unwrap(), host::arms(9, 4));
        let steps = engine.compile_fn(staged::steps).unwrap();
        assert_eq!(steps.call(11).unwrap(), host::steps(11));
        let value_or_leave = engine.compile_fn(staged::value_or_leave).unwrap();
        for x in [0, 5, 6, 15, 16, 100] {
            assert_eq!(value_or_leave.call(x).unwrap(), host::value_or_leave(x), "{x}");
        }
    });
}

#[function]
fn sum_above(values: &[i64], limit: i64) -> i64 {
    let mut sum = 0;
    for value in values {
        if value > limit {
            sum += value;
        }
    }
    sum
}

#[function]
fn prefix_sums(values: &mut [i64]) {
    if values.len() == 0 {
        return;
    }
    for i in 1..values.len() {
        values[i] += values[i - 1];
    }
    values[0] = -values[0];
}

const WITH_BIAS: bool = true;

#[function]
fn polynomial(x: f64) -> f64 {
    #[host]
    let mut degree = 0;
    let mut result = 0.0;
    #[host]
    for c in [3.0, 2.0, 1.0] {
        result = result * x + c;
        #[host]
        if degree > 5 {
            break;
        }
        host!(degree += 1);
    }
    #[host]
    if WITH_BIAS && host!(degree == 3) {
        result += 100.0;
    }
    #[host]
    match degree {
        3 => result += 1000.0,
        _ => unreachable!(),
    }
    result
}

#[function]
fn scaled<T: nautilus_jit::Number>(x: T, y: T) -> T
where
    Val<T>: std::ops::Mul<Output = Val<T>>,
{
    x * y
}

#[function]
fn constant() -> u8 {
    7
}

#[function]
/// # Safety
/// `p` points to two values.
unsafe fn second(p: *const i32) -> i32 {
    unsafe { p.at(1).load() }
}

#[test]
fn slices_hosts_and_generics() {
    on_every_backend(|engine| {
        assert_eq!(engine.compile_fn(sum_above).unwrap().call(&[1, 5, 9], 4).unwrap(), 14);
        let prefix = engine.compile_fn(prefix_sums).unwrap();
        let mut values = [1, 2, 3, 4];
        prefix.call(&mut values).unwrap();
        assert_eq!(values, [-1, 3, 6, 10]);
        prefix.call(&mut []).unwrap();
        assert_eq!(engine.compile_fn(polynomial).unwrap().call(2.0).unwrap(), 1117.0);
        assert_eq!(engine.compile_fn(scaled::<f32>).unwrap().call(2.0, 1.5).unwrap(), 3.0);
        assert_eq!(engine.compile_fn(scaled::<i8>).unwrap().call(2, 5).unwrap(), 10);
        assert_eq!(engine.compile_fn(constant).unwrap().call().unwrap(), 7);
        let f = engine.compile_fn(|p: ConstPtr<i32>| unsafe { second(p) }).unwrap();
        assert_eq!(unsafe { f.call_unchecked([3, 4].as_ptr()) }.unwrap(), 4);
    });
}

#[test]
fn it_builds_the_same_code_as_closures() {
    let mut native = Module::new();
    native.function("f", sum_above).unwrap();
    let mut closures = Module::new();
    closures
        .function("f", |values: Slice<i64>, limit: Val<i64>| {
            let sum = Var::new(0);
            values.for_each(|value| if_(value.gt(limit), || sum.set(sum + value)));
            sum.get()
        })
        .unwrap();
    let text = native.to_ir_text().unwrap();
    assert!(text.contains("add"), "{text}");
    assert_eq!(text, closures.to_ir_text().unwrap());
}

#[test]
fn a_mistake_is_reported_with_its_place() {
    #[function]
    fn wrong(x: i64) -> i64 {
        #[host]
        let mut last = x;
        #[host]
        let _ = &mut last;
        break;
        last
    }
    let line = line!() - 3;
    let error = Engine::new().unwrap().compile_fn(wrong);
    let Err(Error::Build { at: Some(at), .. }) = error else {
        panic!("{error:?}")
    };
    assert_eq!((at.line(), at.file()), (line, file!()));
}
