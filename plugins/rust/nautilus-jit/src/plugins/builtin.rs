//! The plugin `builtin`: arithmetic that reports an overflow, 128-bit integers, and prefetching.
use super::extension::{assign, constant, extension_type, operation, variable};
use super::raw_intrinsic;
use crate::control_flow::Merge;
use crate::ptr::Ptr;
use crate::sys;
use crate::types::{operand, IntoVal, Scalar};
use crate::val::Val;
use std::fmt;
use std::marker::PhantomData;
use std::ops;

/// An operation of the plugin with a number as the result.
#[track_caller]
fn number<T: Scalar>(name: &str, operands: &[sys::NautilusValue]) -> Val<T> {
    Val::from_raw(operation(name, T::TYPE, operands))
}

macro_rules! overflowing {
    ($($type:ident $width:literal;)*) => {$(
        /// With the plugin `builtin`.
        impl Val<$type> {
            /// The wrapped sum, and whether it overflowed.
            #[track_caller]
            pub fn overflowing_add(self, other: impl IntoVal<$type>) -> (Self, Val<bool>) {
                let other = other.into_val();
                (self + other, number(concat!("builtin.add_overflows_", $width), &[self.raw(), other.raw()]))
            }
            /// The wrapped difference, and whether it overflowed.
            #[track_caller]
            pub fn overflowing_sub(self, other: impl IntoVal<$type>) -> (Self, Val<bool>) {
                let other = other.into_val();
                (self - other, number(concat!("builtin.sub_overflows_", $width), &[self.raw(), other.raw()]))
            }
            /// The wrapped product, and whether it overflowed.
            #[track_caller]
            pub fn overflowing_mul(self, other: impl IntoVal<$type>) -> (Self, Val<bool>) {
                let other = other.into_val();
                (self * other, number(concat!("builtin.mul_overflows_", $width), &[self.raw(), other.raw()]))
            }
        }
    )*};
}
overflowing! { i32 "i32"; i64 "i64"; isize "i64"; }

/// How long data that is prefetched will be needed.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Locality {
    /// Once: it need not stay in the caches.
    None,
    /// For a short time.
    Low,
    /// For some time.
    Moderate,
    /// For long: it should be in every cache.
    High,
}
macro_rules! prefetch {
    ($($pointer:ident)*) => {$(
        /// With the plugin `builtin`.
        impl<T: 'static> Val<*$pointer T> {
            /// Asks the CPU to load what the pointer points to, which may be nothing. It does not wait for it.
            #[track_caller]
            pub fn prefetch_read(self, locality: Locality) {
                raw_intrinsic(&format!("builtin.prefetch_read_{}", locality.name()), &[self.raw()]);
            }
            /// [`prefetch_read`](Self::prefetch_read) for memory that will be written.
            #[track_caller]
            pub fn prefetch_write(self, locality: Locality) {
                raw_intrinsic(&format!("builtin.prefetch_write_{}", locality.name()), &[self.raw()]);
            }
        }
    )*};
}
prefetch!(const mut);
impl Locality {
    fn name(self) -> &'static str {
        match self {
            Locality::None => "none",
            Locality::Low => "low",
            Locality::Moderate => "moderate",
            Locality::High => "high",
        }
    }
}

/// An `i128` of compiled code. A function takes and returns one as its two halves, or through memory.
#[derive(Clone, Copy)]
#[must_use = "a value that nothing uses is computed for nothing"]
pub struct Int128(sys::NautilusValue, PhantomData<*const i128>);
impl fmt::Debug for Int128 {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Int128(%{})", self.0.id)
    }
}

impl From<i128> for Int128 {
    #[track_caller]
    fn from(value: i128) -> Self {
        // the low half is the first one on every CPU
        let halves = [value as u64, (value >> 64) as u64].map(u64::to_ne_bytes);
        Int128::from_raw(constant(int128_type(), halves.as_flattened()))
    }
}
impl From<Val<i64>> for Int128 {
    #[track_caller]
    fn from(value: Val<i64>) -> Self {
        Int128::from_halves(value.cast::<u64>(), value >> 63)
    }
}
impl From<Val<u64>> for Int128 {
    #[track_caller]
    fn from(value: Val<u64>) -> Self {
        Int128::from_halves(value, 0)
    }
}

#[track_caller]
fn int128_type() -> sys::NautilusType {
    extension_type("builtin.i128")
}

impl Int128 {
    fn from_raw(raw: sys::NautilusValue) -> Self {
        Int128(raw, PhantomData)
    }
    #[track_caller]
    fn make(name: &str, operands: &[sys::NautilusValue]) -> Self {
        Int128::from_raw(operation(name, int128_type(), operands))
    }

    /// `low + (high << 64)`
    #[track_caller]
    pub fn from_halves(low: impl IntoVal<u64>, high: impl IntoVal<i64>) -> Self {
        Int128::make("builtin.i128_make", &[operand(low), operand(high)])
    }
    /// The low 64 bits.
    #[track_caller]
    pub fn low(self) -> Val<u64> {
        number("builtin.i128_low", &[self.0])
    }
    /// The high 64 bits.
    #[track_caller]
    pub fn high(self) -> Val<i64> {
        number("builtin.i128_high", &[self.0])
    }
    /// Reads one from memory.
    ///
    /// # Safety
    /// As for [`Ptr::load`](Val::load).
    #[track_caller]
    pub unsafe fn load(pointer: impl Into<Val<*const i128>>) -> Self {
        Int128::make("builtin.i128_load", &[pointer.into().raw()])
    }
    /// Writes it to memory.
    ///
    /// # Safety
    /// As for [`Ptr::store`](Val::store).
    #[track_caller]
    pub unsafe fn store(self, pointer: Ptr<i128>) {
        let nothing = sys::NAUTILUS_TYPE_VOID as sys::NautilusType;
        operation("builtin.i128_store", nothing, &[pointer.raw(), self.0]);
    }

    #[track_caller]
    fn shifted(self, name: &str, by: impl IntoVal<u32>) -> Self {
        // modulo the width, as the shifts of `Val`
        let by = by.into_val() & 127;
        Int128::make(name, &[self.0, by.raw()])
    }
    #[track_caller]
    fn quotient(self, name: &str, divisor: Int128) -> Self {
        // it may throw, which an operation must not
        Int128::from_raw(raw_intrinsic(name, &[self.0, divisor.0]))
    }

    /// `self == other`
    #[track_caller]
    pub fn eq(self, other: impl Into<Int128>) -> Val<bool> {
        number("builtin.i128_eq", &[self.0, other.into().0])
    }
    /// `self != other`
    #[track_caller]
    pub fn ne(self, other: impl Into<Int128>) -> Val<bool> {
        !self.eq(other)
    }
    /// `self < other`
    #[track_caller]
    pub fn lt(self, other: impl Into<Int128>) -> Val<bool> {
        number("builtin.i128_lt", &[self.0, other.into().0])
    }
    /// `self <= other`
    #[track_caller]
    pub fn le(self, other: impl Into<Int128>) -> Val<bool> {
        !other.into().lt(self)
    }
    /// `self > other`
    #[track_caller]
    pub fn gt(self, other: impl Into<Int128>) -> Val<bool> {
        other.into().lt(self)
    }
    /// `self >= other`
    #[track_caller]
    pub fn ge(self, other: impl Into<Int128>) -> Val<bool> {
        !self.lt(other)
    }

    /// The wrapped sum, and whether it overflowed.
    #[track_caller]
    pub fn overflowing_add(self, other: impl Into<Int128>) -> (Self, Val<bool>) {
        let other = other.into();
        (self + other, number("builtin.i128_add_overflows", &[self.0, other.0]))
    }
    /// The wrapped difference, and whether it overflowed.
    #[track_caller]
    pub fn overflowing_sub(self, other: impl Into<Int128>) -> (Self, Val<bool>) {
        let other = other.into();
        (self - other, number("builtin.i128_sub_overflows", &[self.0, other.0]))
    }
    /// The wrapped product, and whether it overflowed.
    #[track_caller]
    pub fn overflowing_mul(self, other: impl Into<Int128>) -> (Self, Val<bool>) {
        let other = other.into();
        (self * other, number("builtin.i128_mul_overflows", &[self.0, other.0]))
    }
}

macro_rules! int128_operators {
    ($($operator:ident $method:ident $kind:ident $name:literal;)*) => {$(
        impl<R: Into<Int128>> ops::$operator<R> for Int128 {
            type Output = Int128;
            #[track_caller]
            fn $method(self, other: R) -> Int128 {
                int128_operators!(@$kind self, $name, other.into())
            }
        }
    )*};
    (@operation $left:expr, $name:literal, $right:expr) => { Int128::make($name, &[$left.0, $right.0]) };
    (@quotient $left:expr, $name:literal, $right:expr) => { $left.quotient($name, $right) };
}
int128_operators! {
    Add add operation "builtin.i128_add";
    Sub sub operation "builtin.i128_sub";
    Mul mul operation "builtin.i128_mul";
    Div div quotient "builtin.i128_div";
    Rem rem quotient "builtin.i128_rem";
    BitAnd bitand operation "builtin.i128_and";
    BitOr bitor operation "builtin.i128_or";
    BitXor bitxor operation "builtin.i128_xor";
}
impl<R: IntoVal<u32>> ops::Shl<R> for Int128 {
    type Output = Int128;
    #[track_caller]
    fn shl(self, by: R) -> Int128 {
        self.shifted("builtin.i128_shl", by)
    }
}
impl<R: IntoVal<u32>> ops::Shr<R> for Int128 {
    type Output = Int128;
    #[track_caller]
    fn shr(self, by: R) -> Int128 {
        self.shifted("builtin.i128_shr", by)
    }
}
impl ops::Neg for Int128 {
    type Output = Int128;
    #[track_caller]
    fn neg(self) -> Int128 {
        Int128::make("builtin.i128_neg", &[self.0])
    }
}
impl ops::Not for Int128 {
    type Output = Int128;
    #[track_caller]
    fn not(self) -> Int128 {
        Int128::make("builtin.i128_not", &[self.0])
    }
}

/// An `i128` that is changed in a loop or a branch.
#[derive(Clone, Copy)]
pub struct Int128Var(Int128);
impl fmt::Debug for Int128Var {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Int128Var(%{})", self.0 .0.id)
    }
}
impl Int128Var {
    /// A variable that starts with `initial`.
    #[track_caller]
    pub fn new(initial: impl Into<Int128>) -> Self {
        Int128Var(Int128::from_raw(variable(initial.into().0)))
    }
    /// The value that it has now.
    #[track_caller]
    pub fn get(self) -> Int128 {
        Int128::from_raw(variable(self.0 .0))
    }
    /// Gives it another value.
    #[track_caller]
    pub fn set(self, new: impl Into<Int128>) {
        assign(self.0 .0, new.into().0);
    }
}
/// The value of [`if_else`](crate::if_else) can be an `Int128`.
impl Merge for Int128 {
    type Slot = Int128Var;
    #[track_caller]
    fn slot() -> Int128Var {
        Int128Var::new(0)
    }
    #[track_caller]
    fn put(self, slot: Int128Var) {
        slot.set(self);
    }
    #[track_caller]
    fn take(slot: Int128Var) -> Self {
        slot.get()
    }
}
impl From<Int128Var> for Int128 {
    #[track_caller]
    fn from(variable: Int128Var) -> Self {
        variable.get()
    }
}
