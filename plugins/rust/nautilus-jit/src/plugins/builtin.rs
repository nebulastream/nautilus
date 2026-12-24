//! The plugin `builtin`: arithmetic that reports an overflow, 128-bit integers, and prefetching.
use super::{raw_intrinsic, scalar_intrinsic};
use crate::ptr::{stack_slot, Ptr};
use crate::sys;
use crate::types::{operand, IntoVal};
use crate::val::Val;
use std::fmt;
use std::ops;

macro_rules! overflowing {
    ($($type:ident $width:literal;)*) => {$(
        /// With the plugin `builtin`.
        impl Val<$type> {
            #[track_caller]
            fn overflowing(self, name: &str, other: impl IntoVal<$type>) -> (Self, Val<bool>) {
                let out = stack_slot::<$type>();
                let overflow = scalar_intrinsic(name, &[self.raw(), operand(other), out.raw()]);
                // SAFETY: the function has written the slot
                (unsafe { out.load() }, overflow)
            }
            /// The wrapped sum, and whether it overflowed.
            #[track_caller]
            pub fn overflowing_add(self, other: impl IntoVal<$type>) -> (Self, Val<bool>) {
                self.overflowing(concat!("builtin.add_overflow_", $width), other)
            }
            /// The wrapped difference, and whether it overflowed.
            #[track_caller]
            pub fn overflowing_sub(self, other: impl IntoVal<$type>) -> (Self, Val<bool>) {
                self.overflowing(concat!("builtin.sub_overflow_", $width), other)
            }
            /// The wrapped product, and whether it overflowed.
            #[track_caller]
            pub fn overflowing_mul(self, other: impl IntoVal<$type>) -> (Self, Val<bool>) {
                self.overflowing(concat!("builtin.mul_overflow_", $width), other)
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

/// An `i128` of compiled code. It lives in the frame of the function; the parameters of a function are its two halves.
#[derive(Clone, Copy)]
#[must_use = "a value that nothing uses is computed for nothing"]
pub struct Int128(Ptr<i128>);
impl fmt::Debug for Int128 {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Int128({:?})", self.0)
    }
}

impl From<i128> for Int128 {
    #[track_caller]
    fn from(constant: i128) -> Self {
        Int128::from_halves(constant as u64, (constant >> 64) as i64)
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

impl Int128 {
    /// `low + (high << 64)`
    #[track_caller]
    pub fn from_halves(low: impl IntoVal<u64>, high: impl IntoVal<i64>) -> Self {
        let slot = stack_slot::<i128>();
        // SAFETY: the slot is ours, and both halves are inside of it
        unsafe {
            slot.cast_ptr::<u64>().store(low);
            slot.cast_ptr::<i64>().at(1).store(high);
        }
        Int128(slot)
    }
    /// The low 64 bits.
    #[track_caller]
    pub fn low(self) -> Val<u64> {
        // SAFETY: the slot was written when the value was made, here and below
        unsafe { self.0.cast_ptr::<u64>().load() }
    }
    /// The high 64 bits.
    #[track_caller]
    pub fn high(self) -> Val<i64> {
        unsafe { self.0.cast_ptr::<i64>().at(1).load() }
    }
    /// Reads one from memory.
    ///
    /// # Safety
    /// As for [`Ptr::load`](Val::load).
    #[track_caller]
    pub unsafe fn load(pointer: impl Into<Val<*const i128>>) -> Self {
        let halves = pointer.into().cast_ptr::<u64>();
        // SAFETY: the caller promises it
        unsafe { Int128::from_halves(halves.load(), halves.at(1).load().cast::<i64>()) }
    }
    /// Writes it to memory.
    ///
    /// # Safety
    /// As for [`Ptr::store`](Val::store).
    #[track_caller]
    pub unsafe fn store(self, pointer: Ptr<i128>) {
        // SAFETY: the caller promises it
        unsafe {
            pointer.cast_ptr::<u64>().store(self.low());
            pointer.cast_ptr::<i64>().at(1).store(self.high());
        }
    }

    /// What a function returned: a pointer to memory that later calls use again, so the value is copied out of it.
    #[track_caller]
    fn copied(result: sys::NautilusValue) -> Self {
        // SAFETY: it is valid until then
        unsafe { Int128::load(Val::<*const i128>::from_raw(result)) }
    }
    #[track_caller]
    fn binary(self, name: &str, other: Int128) -> Self {
        Int128::copied(raw_intrinsic(name, &[self.0.raw(), other.0.raw()]))
    }
    #[track_caller]
    fn shifted(self, name: &str, by: impl IntoVal<u32>) -> Self {
        // modulo the width, as the shifts of `Val`
        let by = by.into_val() & 127;
        Int128::copied(raw_intrinsic(name, &[self.0.raw(), by.raw()]))
    }

    /// `self == other`
    #[track_caller]
    pub fn eq(self, other: impl Into<Int128>) -> Val<bool> {
        scalar_intrinsic("builtin.int128_eq", &[self.0.raw(), other.into().0.raw()])
    }
    /// `self != other`
    #[track_caller]
    pub fn ne(self, other: impl Into<Int128>) -> Val<bool> {
        !self.eq(other)
    }
    /// `self < other`
    #[track_caller]
    pub fn lt(self, other: impl Into<Int128>) -> Val<bool> {
        scalar_intrinsic("builtin.int128_lt", &[self.0.raw(), other.into().0.raw()])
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

    #[track_caller]
    fn overflowing(self, name: &str, other: Int128) -> (Self, Val<bool>) {
        let out = stack_slot::<i128>();
        let overflow = scalar_intrinsic(name, &[self.0.raw(), other.0.raw(), out.raw()]);
        (Int128(out), overflow)
    }
    /// The wrapped sum, and whether it overflowed.
    #[track_caller]
    pub fn overflowing_add(self, other: impl Into<Int128>) -> (Self, Val<bool>) {
        self.overflowing("builtin.add_overflow_i128", other.into())
    }
    /// The wrapped difference, and whether it overflowed.
    #[track_caller]
    pub fn overflowing_sub(self, other: impl Into<Int128>) -> (Self, Val<bool>) {
        self.overflowing("builtin.sub_overflow_i128", other.into())
    }
    /// The wrapped product, and whether it overflowed.
    #[track_caller]
    pub fn overflowing_mul(self, other: impl Into<Int128>) -> (Self, Val<bool>) {
        self.overflowing("builtin.mul_overflow_i128", other.into())
    }
}

macro_rules! int128_operators {
    ($($operator:ident $method:ident $name:literal;)*) => {$(
        impl<R: Into<Int128>> ops::$operator<R> for Int128 {
            type Output = Int128;
            #[track_caller]
            fn $method(self, other: R) -> Int128 {
                self.binary($name, other.into())
            }
        }
    )*};
}
int128_operators! {
    Add add "builtin.int128_add";
    Sub sub "builtin.int128_sub";
    Mul mul "builtin.int128_mul";
    Div div "builtin.int128_div";
    Rem rem "builtin.int128_rem";
    BitAnd bitand "builtin.int128_and";
    BitOr bitor "builtin.int128_or";
    BitXor bitxor "builtin.int128_xor";
}
impl<R: IntoVal<u32>> ops::Shl<R> for Int128 {
    type Output = Int128;
    #[track_caller]
    fn shl(self, by: R) -> Int128 {
        self.shifted("builtin.int128_shl", by)
    }
}
impl<R: IntoVal<u32>> ops::Shr<R> for Int128 {
    type Output = Int128;
    #[track_caller]
    fn shr(self, by: R) -> Int128 {
        self.shifted("builtin.int128_shr", by)
    }
}
impl ops::Neg for Int128 {
    type Output = Int128;
    #[track_caller]
    fn neg(self) -> Int128 {
        Int128::copied(raw_intrinsic("builtin.int128_neg", &[self.0.raw()]))
    }
}
impl ops::Not for Int128 {
    type Output = Int128;
    #[track_caller]
    fn not(self) -> Int128 {
        Int128::copied(raw_intrinsic("builtin.int128_not", &[self.0.raw()]))
    }
}

/// An `i128` that is changed in a loop or a branch.
#[derive(Clone, Copy, Debug)]
pub struct Int128Var(Ptr<i128>);
impl Int128Var {
    /// A variable that starts with `initial`.
    #[track_caller]
    pub fn new(initial: impl Into<Int128>) -> Self {
        let variable = Int128Var(stack_slot());
        variable.set(initial);
        variable
    }
    /// The value that it has now.
    #[track_caller]
    pub fn get(self) -> Int128 {
        // SAFETY: the slot is ours, and written since `new`
        unsafe { Int128::load(self.0) }
    }
    /// Gives it another value.
    #[track_caller]
    pub fn set(self, new: impl Into<Int128>) {
        // SAFETY: the slot is ours
        unsafe { new.into().store(self.0) };
    }
}
impl From<Int128Var> for Int128 {
    #[track_caller]
    fn from(variable: Int128Var) -> Self {
        variable.get()
    }
}
