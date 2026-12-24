//! The plugin `std`: the mathematical functions, bit operations and atomics, as methods with the names of Rust.
use super::{raw_intrinsic, scalar_intrinsic};
use crate::context::reject;
use crate::types::{operand, Integer, IntoVal};
use crate::val::Val;
use std::sync::atomic::Ordering;

macro_rules! float_methods {
    ($($type:ident)*) => {$(
        float_methods!($type:
            /// The square root.
            sqrt "sqrt"; /// The absolute value.
            abs "fabs"; /// The sine, of radians.
            sin "sin"; /// The cosine, of radians.
            cos "cos"; /// The tangent, of radians.
            tan "tan"; /// The arcsine.
            asin "asin"; /// The arccosine.
            acos "acos"; /// The arctangent.
            atan "atan"; /// The hyperbolic sine.
            sinh "sinh"; /// The hyperbolic cosine.
            cosh "cosh"; /// The hyperbolic tangent.
            tanh "tanh"; /// e to the power of this.
            exp "exp"; /// 2 to the power of this.
            exp2 "exp2"; /// The natural logarithm.
            ln "log"; /// The logarithm to the base 2.
            log2 "log2"; /// The logarithm to the base 10.
            log10 "log10"; /// The nearest integer that is not smaller.
            ceil "ceil"; /// The nearest integer that is not larger.
            floor "floor"; /// The integer part.
            trunc "trunc"; /// The nearest integer, away from zero if there are two.
            round "round"; /// The nearest integer, the even one if there are two.
            round_ties_even "rint";
        );
        /// With the plugin `std`.
        impl Val<$type> {
            /// This to the power of `exponent`.
            #[track_caller]
            pub fn powf(self, exponent: impl IntoVal<$type>) -> Self {
                scalar_intrinsic(concat!("std.pow_", stringify!($type)), &[self.raw(), operand(exponent)])
            }
            /// The angle of the point `(other, self)`.
            #[track_caller]
            pub fn atan2(self, other: impl IntoVal<$type>) -> Self {
                scalar_intrinsic(concat!("std.atan2_", stringify!($type)), &[self.raw(), operand(other)])
            }
            /// This with the sign of `sign`.
            #[track_caller]
            pub fn copysign(self, sign: impl IntoVal<$type>) -> Self {
                scalar_intrinsic(concat!("std.copysign_", stringify!($type)), &[self.raw(), operand(sign)])
            }
            /// `self * a + b` with one rounding.
            #[track_caller]
            pub fn mul_add(self, a: impl IntoVal<$type>, b: impl IntoVal<$type>) -> Self {
                scalar_intrinsic(concat!("std.fma_", stringify!($type)), &[self.raw(), operand(a), operand(b)])
            }
        }
    )*};
    ($type:ident: $(#[doc = $doc:literal] $method:ident $name:literal;)*) => {
        /// With the plugin `std`.
        impl Val<$type> {$(
            #[doc = $doc]
            #[track_caller]
            pub fn $method(self) -> Self {
                scalar_intrinsic(concat!("std.", $name, "_", stringify!($type)), &[self.raw()])
            }
        )*}
    };
}
float_methods!(f32 f64);

macro_rules! bit_methods {
    ($($type:ident as $unsigned:ident;)*) => {$(
        /// With the plugin `std`.
        impl Val<$type> {
            #[track_caller]
            fn bits(self, name: &str) -> Val<$unsigned> {
                scalar_intrinsic(name, &[self.cast::<$unsigned>().raw()])
            }
            #[track_caller]
            fn rotated(self, name: &str, n: impl IntoVal<u32>) -> Self {
                let n = n.into_val().cast::<$unsigned>() % (<$type>::BITS as $unsigned);
                scalar_intrinsic::<$unsigned>(name, &[self.cast::<$unsigned>().raw(), n.raw()]).cast()
            }
            /// The number of ones in the binary representation.
            #[track_caller]
            pub fn count_ones(self) -> Val<u32> {
                self.bits(concat!("std.popcount_", stringify!($unsigned))).cast()
            }
            /// The number of zeros in the binary representation.
            #[track_caller]
            pub fn count_zeros(self) -> Val<u32> {
                (!self).count_ones()
            }
            /// The number of zeros in front of the highest one; the width of the type for 0.
            #[track_caller]
            pub fn leading_zeros(self) -> Val<u32> {
                self.bits(concat!("std.countl_zero_", stringify!($unsigned))).cast()
            }
            /// The number of zeros behind the lowest one; the width of the type for 0.
            #[track_caller]
            pub fn trailing_zeros(self) -> Val<u32> {
                self.bits(concat!("std.countr_zero_", stringify!($unsigned))).cast()
            }
            /// Shifts to the left by `n` bits, and those that fall out in on the right.
            #[track_caller]
            pub fn rotate_left(self, n: impl IntoVal<u32>) -> Self {
                self.rotated(concat!("std.rotl_", stringify!($unsigned)), n)
            }
            /// Shifts to the right by `n` bits, and those that fall out in on the left.
            #[track_caller]
            pub fn rotate_right(self, n: impl IntoVal<u32>) -> Self {
                self.rotated(concat!("std.rotr_", stringify!($unsigned)), n)
            }
        }
    )*};
}
bit_methods! {
    u8 as u8; u16 as u16; u32 as u32; u64 as u64; usize as u64;
    i8 as u8; i16 as u16; i32 as u32; i64 as u64; isize as u64;
}
macro_rules! swap_methods {
    ($($type:ident as $unsigned:ident;)*) => {$(
        /// With the plugin `std`.
        impl Val<$type> {
            /// The bytes in the opposite order.
            #[track_caller]
            pub fn swap_bytes(self) -> Self {
                self.bits(concat!("std.byteswap_", stringify!($unsigned))).cast()
            }
        }
    )*};
}
swap_methods! {
    u16 as u16; u32 as u32; u64 as u64; usize as u64; i16 as u16; i32 as u32; i64 as u64; isize as u64;
}

/// An integer that several threads can change at once: those of 32 and 64 bits.
pub trait Atomic: Integer {
    #[doc(hidden)]
    const NAME: &'static str;
}
macro_rules! atomic {
    ($($type:ident $name:literal;)*) => { $(impl Atomic for $type { const NAME: &'static str = $name; })* };
}
atomic! { i32 "int32_t"; i64 "int64_t"; isize "int64_t"; u32 "uint32_t"; u64 "uint64_t"; usize "uint64_t"; }

/// The name for an order, one that is at least as strong if there is none of its own.
#[track_caller]
fn order(order: Ordering, own: &[(Ordering, &'static str)], operation: &str) -> &'static str {
    if operation == "load" && matches!(order, Ordering::Release | Ordering::AcqRel)
        || operation == "store" && matches!(order, Ordering::Acquire | Ordering::AcqRel)
    {
        reject(format!("an atomic {operation} cannot be {order:?}"));
    }
    own.iter()
        .find(|(known, _)| *known == order)
        .map_or("seqcst", |(_, name)| name)
}

/// Atomics, with the plugin `std`.
macro_rules! atomic_methods {
    ($($(#[$doc:meta])* $method:ident $operation:literal;)*) => {
        /// With the plugin `std`.
        impl<T: Atomic> Val<*mut T> {
            /// Reads the value.
            ///
            /// # Safety
            /// Whenever the compiled code gets here, the pointer is valid for an atomic access, as for
            /// `AtomicU64::from_ptr`. This is so for the other atomic methods as well.
            #[track_caller]
            pub unsafe fn atomic_load(self, ordering: Ordering) -> Val<T> {
                let names = [(Ordering::Relaxed, "relaxed"), (Ordering::Acquire, "acquire")];
                let order = order(ordering, &names, "load");
                scalar_intrinsic(&format!("std.atomic_load_{}_{order}", T::NAME), &[self.raw()])
            }
            /// Writes the value.
            ///
            /// # Safety
            /// As for [`atomic_load`](Self::atomic_load).
            #[track_caller]
            pub unsafe fn atomic_store(self, new: impl IntoVal<T>, ordering: Ordering) {
                let names = [(Ordering::Relaxed, "relaxed"), (Ordering::Release, "release")];
                let order = order(ordering, &names, "store");
                raw_intrinsic(&format!("std.atomic_store_{}_{order}", T::NAME), &[self.raw(), operand(new)]);
            }
            /// Writes `new` if the value is `current`. Returns the value that was there, and whether it was `current`.
            ///
            /// # Safety
            /// As for [`atomic_load`](Self::atomic_load).
            #[track_caller]
            pub unsafe fn atomic_compare_exchange(
                self,
                current: impl IntoVal<T>,
                new: impl IntoVal<T>,
            ) -> (Val<T>, Val<bool>) {
                let expected = crate::stack_slot::<T>();
                // SAFETY: the slot is ours
                unsafe { expected.store(current) };
                let name = format!("std.atomic_cmpxchg_strong_{}_seqcst", T::NAME);
                let done = scalar_intrinsic(&name, &[self.raw(), expected.raw(), operand(new)]);
                // SAFETY: as above
                (unsafe { expected.load() }, done)
            }
            $($(#[$doc])*
            ///
            /// # Safety
            /// As for [`atomic_load`](Self::atomic_load).
            #[track_caller]
            pub unsafe fn $method(self, operand: impl IntoVal<T>, ordering: Ordering) -> Val<T> {
                let order = order(ordering, &[(Ordering::Relaxed, "relaxed")], $operation);
                let name = format!("std.atomic_{}_{}_{order}", $operation, T::NAME);
                scalar_intrinsic(&name, &[self.raw(), crate::types::operand(operand)])
            })*
        }
    };
}
atomic_methods! {
    /// Writes the value and returns the old one.
    atomic_swap "exchange";
    /// Adds to the value, wrapping, and returns the old one.
    atomic_fetch_add "fetch_add";
    /// Subtracts from the value, wrapping, and returns the old one.
    atomic_fetch_sub "fetch_sub";
    /// The bitwise and with the value; returns the old one.
    atomic_fetch_and "fetch_and";
    /// The bitwise or with the value; returns the old one.
    atomic_fetch_or "fetch_or";
    /// The bitwise exclusive or with the value; returns the old one.
    atomic_fetch_xor "fetch_xor";
}
