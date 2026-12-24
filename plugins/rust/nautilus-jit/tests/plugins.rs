//! The plugins std, builtin and simd, and the hints of specialization, on every backend.
#![cfg(all(feature = "std", feature = "builtin", feature = "simd", feature = "specialization"))]
mod common;
use common::on_every_backend;
use nautilus_jit::builtin::{Int128, Int128Var, Locality};
use nautilus_jit::prelude::*;
use nautilus_jit::simd::{lanes, Element, Mask, Vector, VectorVar};
use nautilus_jit::{has_intrinsic, intrinsic, Error, IndexOutOfBounds};
use std::sync::atomic::{AtomicU64, Ordering};

#[test]
fn mathematical_functions() {
    on_every_backend(|engine| {
        macro_rules! check {
            ($type:ident: $($method:ident)*) => {$(
                let f = engine.compile_fn(|x: Val<$type>| x.$method()).unwrap();
                for x in [0.3, 0.75, 1.0] {
                    let (found, expected) = (f.call(x).unwrap(), $type::$method(x));
                    assert!((found - expected).abs() <= 1e-6 * expected.abs(), "{}({x})", stringify!($method));
                }
            )*};
        }
        check!(f64: sqrt abs sin cos tan asin acos atan sinh cosh tanh exp exp2 ln log2 log10 ceil floor trunc round);
        check!(f32: sqrt abs sin cos exp ln floor round_ties_even);
        let f = engine
            .compile_fn(|x: Val<f64>| x.round() * 10.0 + x.round_ties_even())
            .unwrap();
        assert_eq!(f.call(2.5).unwrap(), 32.0);
        assert_eq!(f.call(-2.5).unwrap(), -32.0);
        let f = engine
            .compile_fn(|x: Val<f64>, y: Val<f64>| x.powf(y) + x.mul_add(y, 1.0) + x.atan2(y) + y.copysign(-x))
            .unwrap();
        let (x, y) = (1.5f64, 2.5f64);
        let expected = x.powf(y) + x.mul_add(y, 1.0) + x.atan2(y) + y.copysign(-x);
        assert!((f.call(x, y).unwrap() - expected).abs() < 1e-12);
        let f = engine.compile_fn(|x: Val<i8>| x.abs()).unwrap();
        assert_eq!(
            (f.call(-5).unwrap(), f.call(5).unwrap(), f.call(-128).unwrap()),
            (5, 5, -128)
        );
    });
}

#[test]
fn bit_operations() {
    on_every_backend(|engine| {
        macro_rules! check {
            ($($type:ident)*) => {$(
                let f = engine
                    .compile_fn(|x: Val<$type>, n: Val<u32>| {
                        let counts = x.count_ones() + x.count_zeros() * 100 + x.leading_zeros() * 10_000;
                        (counts + x.trailing_zeros() * 1_000_000).cast::<u64>()
                            ^ x.rotate_left(n).cast::<u64>().rotate_left(32) ^ x.rotate_right(n).cast::<u64>()
                    })
                    .unwrap();
                for (x, n) in [(0, 0), (1, 1), (0x5a, 3), ($type::MAX, 100), ($type::MIN, 7)] {
                    let counts = x.count_ones() + x.count_zeros() * 100 + x.leading_zeros() * 10_000;
                    let expected = u64::from(counts + x.trailing_zeros() * 1_000_000)
                        ^ (x.rotate_left(n) as u64).rotate_left(32) ^ x.rotate_right(n) as u64;
                    assert_eq!(f.call(x, n).unwrap(), expected, "{}: {x} {n}", stringify!($type));
                }
            )*};
        }
        check!(u8 u16 u32 u64 usize i8 i16 i32 i64 isize);
        let f = engine.compile_fn(|x: Val<i32>| x.swap_bytes()).unwrap();
        assert_eq!(f.call(0x1234_5678).unwrap(), 0x7856_3412);
    });
}

#[test]
fn atomics() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|counter: Ptr<u64>, n: Val<u64>| {
                // SAFETY: the callers pass an atomic
                for_(0, n, |_| unsafe {
                    let _ = counter.atomic_fetch_add(1, Ordering::Relaxed);
                });
            })
            .unwrap();
        let counter = AtomicU64::new(0);
        std::thread::scope(|scope| {
            for _ in 0..4 {
                scope.spawn(|| unsafe { f.call_unchecked(counter.as_ptr(), 1000) }.unwrap());
            }
        });
        assert_eq!(counter.into_inner(), 4000);

        let f = engine
            .compile_fn(|p: Ptr<i32>, expected: Val<i32>| unsafe {
                let old = p.atomic_load(Ordering::Acquire);
                p.atomic_store(old * 2, Ordering::Release);
                let or = p.atomic_fetch_or(1, Ordering::SeqCst);
                let and = p.atomic_fetch_and(0xff, Ordering::SeqCst);
                let xor = p.atomic_fetch_xor(2, Ordering::SeqCst);
                let sub = p.atomic_fetch_sub(1, Ordering::AcqRel);
                let swapped = p.atomic_swap(50, Ordering::SeqCst);
                let (seen, done) = p.atomic_compare_exchange(expected, 60);
                (((((or * 100 + and) * 100 + xor) * 100 + sub) * 100 + swapped) * 10).bitxor_low(done) + (seen - 50)
            })
            .unwrap();
        for (expected, end) in [(50, 60), (51, 50)] {
            let mut value = 10;
            let result = unsafe { f.call_unchecked(&mut value, expected) }.unwrap();
            let (or, and, xor, sub, swapped) = (20i32, 21, 21, 23, 22);
            let digits = (((or * 100 + and) * 100 + xor) * 100 + sub)
                .wrapping_mul(100)
                .wrapping_add(swapped);
            assert_eq!(result, digits.wrapping_mul(10) ^ i32::from(expected == 50));
            assert_eq!(value, end);
        }
        let error = engine.compile_fn(|p: Ptr<i32>| unsafe { p.atomic_load(Ordering::Release) });
        assert!(matches!(error, Err(Error::Build { .. })), "{error:?}");
    });
}
trait BitxorLow {
    fn bitxor_low(self, bit: Val<bool>) -> Self;
}
impl BitxorLow for Val<i32> {
    fn bitxor_low(self, bit: Val<bool>) -> Self {
        self ^ bit.cast::<i32>()
    }
}

#[test]
fn copies_of_memory() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|to: Ptr<i32>, from: ConstPtr<i32>, n: Val<usize>| unsafe {
                to.copy_from_nonoverlapping(from, n);
                to.at(1).copy_from(to, n - 1);
                to.at(n.cast::<isize>()).write_bytes(1, 1);
            })
            .unwrap();
        let mut to = [0; 5];
        unsafe { f.call_unchecked(to.as_mut_ptr(), [1, 2, 3, 4].as_ptr(), 4) }.unwrap();
        assert_eq!(to, [1, 1, 2, 3, 0x0101_0101]);
    });
}

#[test]
fn overflow_and_prefetch() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|a: Val<i64>, b: Val<i64>, out: SliceMut<i64>| {
                let add = a.overflowing_add(b);
                let sub = a.overflowing_sub(b);
                let mul = a.overflowing_mul(b);
                for (i, (value, _)) in [add, sub, mul].into_iter().enumerate() {
                    out.set(i, value);
                }
                add.1.cast::<u8>() | sub.1.cast::<u8>() << 1 | mul.1.cast::<u8>() << 2
            })
            .unwrap();
        for (a, b) in [(3, 4), (i64::MAX, 1), (i64::MIN, 1), (1 << 40, 1 << 40)] {
            let mut out = [0; 3];
            let flags = f.call(a, b, &mut out).unwrap();
            let expected = [a.overflowing_add(b), a.overflowing_sub(b), a.overflowing_mul(b)];
            assert_eq!(out, expected.map(|(value, _)| value));
            assert_eq!(
                flags,
                (0..3).map(|i| u8::from(expected[i].1) << i).sum::<u8>(),
                "{a} {b}"
            );
        }
        let f = engine
            .compile_fn(|values: Slice<i32>| {
                values.as_ptr().at(1000).prefetch_read(Locality::High);
                values.as_ptr().prefetch_read(Locality::None);
                values.len()
            })
            .unwrap();
        assert_eq!(f.call(&[1]).unwrap(), 1);
    });
}

#[test]
fn wide_integers() {
    on_every_backend(|engine| {
        // the first value is used after many others were made
        let factorial = engine
            .compile_fn(|n: Val<i64>, out: Ptr<i128>| {
                let first = Int128::from(n) * 1000;
                let product = Int128Var::new(1);
                for_(1, n + 1, |i| product.set(product.get() * i));
                for_(0, 100, |_| {
                    let _ = Int128::from(n) + 1;
                });
                // SAFETY: the caller passes room for one
                unsafe { (product.get() + first).store(out) };
            })
            .unwrap();
        #[repr(align(16))]
        struct Out(i128);
        let mut out = Out(0);
        unsafe { factorial.call_unchecked(30, &mut out.0) }.unwrap();
        assert_eq!(out.0, (1..=30).product::<i128>() + 30_000);

        let f = engine
            .compile_fn(|low: Val<u64>, high: Val<i64>, shift: Val<u32>, half: Val<bool>| {
                let x = Int128::from_halves(low, high);
                let y = (((-x) << shift) >> 3) ^ !(x / 7 - x % 1000) & (x | 5);
                let sign = (y.lt(0) | y.eq(x)).cast::<u64>();
                select(half, y.high().cast::<u64>(), y.low()) ^ sign
            })
            .unwrap();
        for x in [0x1234_5678_9abc_def0_1122_3344_5566_7788i128, -5, i128::MAX] {
            for shift in [0, 7, 100, 130] {
                let y = ((x.wrapping_neg().wrapping_shl(shift)) >> 3) ^ !(x / 7 - x % 1000) & (x | 5);
                let sign = u64::from(y < 0 || y == x);
                let (low, high) = (x as u64, (x >> 64) as i64);
                assert_eq!(f.call(low, high, shift, false).unwrap(), y as u64 ^ sign);
                assert_eq!(f.call(low, high, shift, true).unwrap(), (y >> 64) as u64 ^ sign);
            }
        }
        let larger = engine
            .compile_fn(|x: Val<i64>| {
                let (x, bound) = (Int128::from(x), Int128::from(-(1 << 70)));
                if_else((x * x).gt(1 << 80), || x * x, || bound).high()
            })
            .unwrap();
        assert_eq!(larger.call(1 << 41).unwrap(), 1 << 18);
        assert_eq!(larger.call(3).unwrap(), -(1 << 6));
        let divide = engine.compile_fn(|x: Val<i64>| (Int128::from(5) / x).low()).unwrap();
        assert_eq!(divide.call(2).unwrap(), 2);
        assert!(matches!(divide.call(0), Err(Error::Exception(_))));
        let overflow = engine
            .compile_fn(|x: Val<i64>| (Int128::from(i128::MAX).overflowing_add(x)).1)
            .unwrap();
        assert!(!overflow.call(0).unwrap());
        assert!(overflow.call(1).unwrap());
    });
}

fn numbers<T: From<i8>>(n: usize) -> Vec<T> {
    (0..n).map(|i| T::from((i * 37 % 101) as i8 - 50)).collect()
}

#[test]
fn vectors_compute_what_scalars_do() {
    fn check<T>(engine: &Engine)
    where
        T: Element + From<i8> + PartialOrd + PartialEq + std::fmt::Debug,
        T: std::ops::Add<Output = T> + std::ops::Sub<Output = T> + std::ops::Mul<Output = T>,
    {
        let clamp = engine
            .compile_fn(|a: Slice<T>, b: Slice<T>, out: SliceMut<T>, limit: Val<T>| {
                a.for_each_vector(
                    |i, a| {
                        let b = b.get_vector(i);
                        let small = (a.lt(b) & a.ne(limit)).select(a * b + limit, a - b);
                        out.set_vector(i, small.max(b.min(a)).min(limit * limit));
                    },
                    |i, a| {
                        let b = b.get(i);
                        let small = select(a.lt(b) & a.ne(limit), a * b + limit, a - b);
                        out.set(i, small.max(b.min(a)).min(limit * limit));
                    },
                );
            })
            .unwrap();
        for n in [0, 1, lanes::<T>(), 50] {
            let (a, mut b) = (numbers::<T>(n), numbers::<T>(n));
            b.reverse();
            let limit = T::from(20);
            let mut out = numbers::<T>(n);
            clamp.call(&a, &b, &mut out, limit).unwrap();
            for i in 0..n {
                let (a, b) = (a[i], b[i]);
                let small = if a < b && a != limit { a * b + limit } else { a - b };
                let low = if a < b { a } else { b };
                let large = if small > low { small } else { low };
                assert_eq!(
                    out[i],
                    if large < limit * limit { large } else { limit * limit },
                    "{n} {i}"
                );
            }
        }
    }
    on_every_backend(|engine| {
        check::<f32>(engine);
        check::<f64>(engine);
        check::<i32>(engine);
        check::<i64>(engine);
    });
}

#[test]
fn reductions_and_elements() {
    on_every_backend(|engine| {
        let lanes = lanes::<i32>();
        let f = engine
            .compile_fn(|values: Slice<i32>, what: Val<i32>| {
                let v = values.get_vector(0);
                let result = Var::new(0);
                let cases: [&dyn Fn() -> Val<i32>; 9] = [
                    &|| v.reduce_sum(),
                    &|| v.reduce_min(),
                    &|| v.reduce_max(),
                    &|| (-v).abs().reduce_sum(),
                    &|| v.extract(what),
                    &|| v.replace(1, 77).extract(1),
                    &|| v.gt(0).count().cast::<i32>(),
                    &|| (v.gt(100).any() | v.ge(-50).all()).cast::<i32>(),
                    &|| (((v << 2) >> 1) ^ 1 & 3 | v).reduce_sum(),
                ];
                for (i, case) in cases.iter().enumerate() {
                    if_(what.eq(i as i32), || result.set(case()));
                }
                result.get()
            })
            .unwrap();
        let values = numbers::<i32>(lanes);
        let expected = [
            values.iter().sum(),
            *values.iter().min().unwrap(),
            *values.iter().max().unwrap(),
            values.iter().map(|x| x.abs()).sum(),
            values[4 % lanes],
            77,
            values.iter().filter(|&&x| x > 0).count() as i32,
            1,
            values.iter().map(|x| (((x << 2) >> 1) ^ 1 & 3) | x).sum(),
        ];
        for (i, expected) in expected.into_iter().enumerate() {
            assert_eq!(f.call(&values, i as i32).unwrap(), expected, "case {i}");
        }
        let float = engine
            .compile_fn(|values: Slice<f64>| {
                let v = values.get_vector(0);
                let roots: Mask<f64> = (v / 2.0).eq(v * 0.5);
                (v.mul_add(2.0, v).reduce_sum(), roots.count()).0 + roots.count().cast::<f64>()
            })
            .unwrap();
        let values = numbers::<f64>(nautilus_jit::simd::lanes::<f64>());
        let expected = values.iter().sum::<f64>() * 3.0 + values.len() as f64;
        assert_eq!(float.call(&values).unwrap(), expected);
        let divide = engine
            .compile_fn(|x: Val<i64>| (Vector::splat(7) / x).reduce_max())
            .unwrap();
        assert_eq!(divide.call(2).unwrap(), 3);
        assert!(matches!(divide.call(0), Err(Error::Exception(_))));
    });
}

#[test]
fn vectors_keep_their_values() {
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|x: Val<i32>| {
                // many vectors are made before the first is used again
                let first = Vector::splat(x);
                let (last, before) = (VectorVar::new(0), VectorVar::new(0));
                for_(0, 100, |i| {
                    before.set(last);
                    last.set(Vector::splat(i));
                });
                let chosen = if_else(x.gt(0), || first + 1, || first - 1);
                first.reduce_max() * 1_000_000
                    + before.get().reduce_max() * 10_000
                    + last.get().reduce_max() * 100
                    + chosen.reduce_min()
            })
            .unwrap();
        assert_eq!(f.call(3).unwrap(), 3_000_000 + 980_000 + 9_900 + 4);
    });
}

#[test]
fn memory_access_of_vectors() {
    on_every_backend(|engine| {
        let n = lanes::<f32>();
        // the addresses are aligned to the element, not to the vector
        let f = engine
            .compile_fn(|from: ConstPtr<f32>, indices: ConstPtr<i32>, to: Ptr<f32>| unsafe {
                let v = Vector::gather(from, indices);
                v.scatter(to, indices);
                let packed = to.at(n as isize);
                let reversed: Vec<i32> = (0..n as i32).rev().collect();
                v.shuffle(v, &reversed).store(packed.at(n as isize));
                v.compress_store(v.gt(0.0), packed)
            })
            .unwrap();
        let from: Vec<f32> = numbers(n + 1);
        let indices: Vec<i32> = [0]
            .into_iter()
            .chain((0..n as i32).map(|i| (i + 1) % n as i32))
            .collect();
        let mut to = vec![0.0; 3 * n + 1];
        let count = unsafe { f.call_unchecked(from[1..].as_ptr(), indices[1..].as_ptr(), to[1..].as_mut_ptr()) };
        let gathered: Vec<f32> = indices[1..].iter().map(|&i| from[1 + i as usize]).collect();
        let positive: Vec<f32> = gathered.iter().copied().filter(|&x| x > 0.0).collect();
        assert_eq!(count.unwrap(), positive.len());
        assert_eq!(to[1..=n], from[1..]);
        assert_eq!(to[1 + n..1 + n + positive.len()], positive);
        assert!(to[1 + 2 * n..].iter().eq(gathered.iter().rev()));

        let get = engine
            .compile_fn(|values: Slice<f32>, i: Val<usize>| values.get_vector(i).reduce_sum())
            .unwrap();
        let values = vec![1.0; n + 2];
        assert_eq!(get.call(&values, 2).unwrap(), n as f32);
        for (length, index, bad) in [
            (n + 2, 3, n + 2),
            (n - 1, 0, n - 1),
            (n + 2, usize::MAX, usize::MAX),
            (0, 0, 0),
        ] {
            let Err(Error::Exception(exception)) = get.call(&values[..length], index) else {
                panic!("{length} {index}")
            };
            let length_and_index = IndexOutOfBounds { index: bad, length };
            assert_eq!(exception.downcast_ref(), Some(&length_and_index));
        }
    });
}

#[test]
fn assumptions() {
    use nautilus_jit::specialization::{assume, assume_separate};
    on_every_backend(|engine| {
        let f = engine
            .compile_fn(|a: Ptr<i64>, b: Ptr<i64>, d: Val<i64>, n: Val<u32>| unsafe {
                d.assume_nonzero();
                d.assume_range(1..=100);
                n.assume_constant(4);
                assume(d.gt(0));
                a.assume_aligned(8);
                assume_separate(a, b);
                a.store(b.load() / d);
                n * 2
            })
            .unwrap();
        let (mut a, mut b) = (0, 100);
        assert_eq!(unsafe { f.call_unchecked(&mut a, &mut b, 7, 4) }.unwrap(), 8);
        assert_eq!(a, 14);
    });
}

#[test]
fn functions_of_other_plugins() {
    assert!(has_intrinsic("std.sqrt_f64") && !has_intrinsic("abacus.add"));
    let engine = Engine::new().unwrap();
    // SAFETY: the signatures of the functions
    let f = engine
        .compile_fn(|x: Val<f64>| unsafe { intrinsic::<f64, (f64,)>("std.sqrt_f64", (x,)) })
        .unwrap();
    assert_eq!(f.call(9.0).unwrap(), 3.0);
    let error = engine.compile_fn(|x: Val<f64>| unsafe { intrinsic::<f64, (f64,)>("abacus.sqrt", (x,)) });
    assert!(
        matches!(&error, Err(Error::Build { message, .. }) if message.contains("plugin `abacus`")),
        "{error:?}"
    );
}
