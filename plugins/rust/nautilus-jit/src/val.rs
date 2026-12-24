//! Values and variables of compiled code, and their operators.
use crate::context::{current, status, value};
use crate::sys;
use crate::types::{operand, Bits, Castable, Integer, IntoVal, Number, Scalar, Signed};
use std::fmt;
use std::marker::PhantomData;
use std::ops;

/// A value of compiled code. It is a name for something that is computed when the code runs, so it is `Copy`, and it
/// never changes: state that changes is in a [`Var`].
///
/// The operators and methods record operations. Comparisons are methods, because `==` has to give a `bool`:
///
/// ```compile_fail
/// # use nautilus_jit::prelude::*;
/// fn f(x: Val<i64>) { if x == 1 {} } // `x.eq(1)`, and `if_`
/// ```
#[must_use = "a value that nothing uses is computed for nothing"]
pub struct Val<T>(sys::NautilusValue, PhantomData<*const T>);

/// A variable of compiled code, which works like a [`Cell`](std::cell::Cell): `get`, `set`, and the assignment
/// operators where it is not shared with a closure.
pub struct Var<T>(sys::NautilusValue, PhantomData<*const T>);

macro_rules! handle {
    ($($name:ident)*) => {$(
        impl<T> Clone for $name<T> {
            fn clone(&self) -> Self {
                *self
            }
        }
        impl<T> Copy for $name<T> {}
        impl<T> fmt::Debug for $name<T> {
            fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
                write!(f, concat!(stringify!($name), "<{}>(%{})"), std::any::type_name::<T>(), self.0.id)
            }
        }
        impl<T> $name<T> {
            pub(crate) fn from_raw(raw: sys::NautilusValue) -> Self {
                $name(raw, PhantomData)
            }
            pub(crate) fn raw(self) -> sys::NautilusValue {
                self.0
            }
        }
    )*};
}
handle!(Val Var);

/// A constant.
impl<T: Scalar> From<T> for Val<T> {
    #[track_caller]
    fn from(constant: T) -> Self {
        constant.into_val()
    }
}
impl<T: Scalar> From<Var<T>> for Val<T> {
    #[track_caller]
    fn from(variable: Var<T>) -> Self {
        variable.get()
    }
}

impl<T: 'static> From<Val<*mut T>> for Val<*const T> {
    fn from(pointer: Val<*mut T>) -> Self {
        pointer.cast_const()
    }
}

impl<T: Scalar> Var<T> {
    /// A variable that starts with `initial`.
    #[track_caller]
    pub fn new(initial: impl IntoVal<T>) -> Self {
        // SAFETY: the function is being built, here and below
        Var::from_raw(value(unsafe {
            sys::nautilus_build_variable(current(), operand(initial))
        }))
    }

    /// The value that it has now.
    #[track_caller]
    pub fn get(self) -> Val<T> {
        // a variable is read where an operation uses it: the copy is what does not change any more
        Val::from_raw(value(unsafe { sys::nautilus_build_variable(current(), self.raw()) }))
    }

    /// Gives it another value.
    #[track_caller]
    pub fn set(self, new: impl IntoVal<T>) {
        status(unsafe { sys::nautilus_build_assign(current(), self.raw(), operand(new)) });
    }

    /// Gives it the value that `f` makes from the one it has.
    #[track_caller]
    pub fn update(self, f: impl FnOnce(Val<T>) -> Val<T>) {
        self.set(f(self.get()));
    }
}

#[track_caller]
fn binary<T>(op: u32, left: sys::NautilusValue, right: sys::NautilusValue) -> Val<T> {
    Val::from_raw(value(unsafe {
        sys::nautilus_build_binary(current(), op as i32, left, right)
    }))
}

macro_rules! operators {
    ($($operator:ident $method:ident, $assign:ident $assign_method:ident, $constant:ident, $bound:ident;)*) => {$(
        impl<T: $bound, R: IntoVal<T>> ops::$operator<R> for Val<T> {
            type Output = Val<T>;
            #[track_caller]
            fn $method(self, right: R) -> Val<T> {
                binary(sys::$constant, self.raw(), operand(right))
            }
        }
        impl<T: $bound, R: IntoVal<T>> ops::$operator<R> for Var<T> {
            type Output = Val<T>;
            #[track_caller]
            fn $method(self, right: R) -> Val<T> {
                binary(sys::$constant, self.raw(), operand(right))
            }
        }
        impl<T: $bound, R: IntoVal<T>> ops::$assign<R> for Var<T> {
            #[track_caller]
            fn $assign_method(&mut self, right: R) {
                self.set(ops::$operator::$method(*self, right));
            }
        }
    )*};
}
operators! {
    Add add, AddAssign add_assign, NAUTILUS_OP_ADD, Number;
    Sub sub, SubAssign sub_assign, NAUTILUS_OP_SUB, Number;
    Mul mul, MulAssign mul_assign, NAUTILUS_OP_MUL, Number;
    Div div, DivAssign div_assign, NAUTILUS_OP_DIV, Number;
    Rem rem, RemAssign rem_assign, NAUTILUS_OP_REM, Integer;
    BitAnd bitand, BitAndAssign bitand_assign, NAUTILUS_OP_AND, Bits;
    BitOr bitor, BitOrAssign bitor_assign, NAUTILUS_OP_OR, Bits;
    BitXor bitxor, BitXorAssign bitxor_assign, NAUTILUS_OP_XOR, Bits;
    Shl shl, ShlAssign shl_assign, NAUTILUS_OP_SHL, Integer;
    Shr shr, ShrAssign shr_assign, NAUTILUS_OP_SHR, Integer;
}

/// A constant on the left of an operator, which needs an implementation for each type.
macro_rules! constant_left {
    ($($operator:ident $method:ident: $($type:ident)*;)*) => {$($(
        impl ops::$operator<Val<$type>> for $type {
            type Output = Val<$type>;
            #[track_caller]
            fn $method(self, right: Val<$type>) -> Val<$type> {
                ops::$operator::$method(Val::from(self), right)
            }
        }
        impl ops::$operator<Var<$type>> for $type {
            type Output = Val<$type>;
            #[track_caller]
            fn $method(self, right: Var<$type>) -> Val<$type> {
                ops::$operator::$method(Val::from(self), right)
            }
        }
    )*)*};
}
constant_left! {
    Add add: i8 i16 i32 i64 isize u8 u16 u32 u64 usize f32 f64;
    Sub sub: i8 i16 i32 i64 isize u8 u16 u32 u64 usize f32 f64;
    Mul mul: i8 i16 i32 i64 isize u8 u16 u32 u64 usize f32 f64;
    Div div: i8 i16 i32 i64 isize u8 u16 u32 u64 usize f32 f64;
    Rem rem: i8 i16 i32 i64 isize u8 u16 u32 u64 usize;
    BitAnd bitand: i8 i16 i32 i64 isize u8 u16 u32 u64 usize bool;
    BitOr bitor: i8 i16 i32 i64 isize u8 u16 u32 u64 usize bool;
    BitXor bitxor: i8 i16 i32 i64 isize u8 u16 u32 u64 usize bool;
    Shl shl: i8 i16 i32 i64 isize u8 u16 u32 u64 usize;
    Shr shr: i8 i16 i32 i64 isize u8 u16 u32 u64 usize;
}

macro_rules! prefix {
    ($($operator:ident $method:ident $build:ident $bound:ident;)*) => {$(
        impl<T: $bound> ops::$operator for Val<T> {
            type Output = Val<T>;
            #[track_caller]
            fn $method(self) -> Val<T> {
                Val::from_raw(value(unsafe { sys::$build(current(), self.raw()) }))
            }
        }
        impl<T: $bound> ops::$operator for Var<T> {
            type Output = Val<T>;
            #[track_caller]
            fn $method(self) -> Val<T> {
                Val::from_raw(value(unsafe { sys::$build(current(), self.raw()) }))
            }
        }
    )*};
}
macro_rules! integer_abs {
    ($($type:ident)*) => {$(
        impl Val<$type> {
            /// The absolute value, which wraps around for the smallest one.
            #[track_caller]
            pub fn abs(self) -> Self {
                select(self.lt(0), -self, self)
            }
        }
    )*};
}
integer_abs!(i8 i16 i32 i64 isize);

prefix! {
    Neg neg nautilus_build_neg Signed;
    Not not nautilus_build_not Bits;
}

macro_rules! comparisons {
    ($($(#[$doc:meta])* $method:ident $constant:ident;)*) => {
        comparisons!(@for Val $($(#[$doc])* $method $constant;)*);
        comparisons!(@for Var $($(#[$doc])* $method $constant;)*);
    };
    (@for $handle:ident $($(#[$doc:meta])* $method:ident $constant:ident;)*) => {
        #[allow(clippy::should_implement_trait)]
        impl<T: Scalar> $handle<T> {$(
            $(#[$doc])*
            #[track_caller]
            pub fn $method(self, other: impl IntoVal<T>) -> Val<bool> {
                let other = operand(other);
                Val::from_raw(value(unsafe {
                    sys::nautilus_build_compare(current(), sys::$constant as i32, self.raw(), other)
                }))
            }
        )*}
    };
}
comparisons! {
    /// `self == other`
    eq NAUTILUS_CMP_EQ;
    /// `self != other`
    ne NAUTILUS_CMP_NE;
    /// `self < other`
    lt NAUTILUS_CMP_LT;
    /// `self <= other`
    le NAUTILUS_CMP_LE;
    /// `self > other`
    gt NAUTILUS_CMP_GT;
    /// `self >= other`
    ge NAUTILUS_CMP_GE;
}

macro_rules! conversions {
    ($($handle:ident)*) => {$(
        impl<T: Castable> $handle<T> {
            /// Converts as `as` does: an integer is truncated or extended, a float that does not fit saturates.
            #[track_caller]
            pub fn cast<U: Castable>(self) -> Val<U> {
                Val::from_raw(value(unsafe { sys::nautilus_build_cast(current(), self.raw(), U::TYPE) }))
            }
        }
        impl<T: Number> $handle<T> {
            /// The smaller of the two, without a branch.
            #[track_caller]
            pub fn min(self, other: impl IntoVal<T>) -> Val<T> {
                let (a, b) = (self.into_val(), other.into_val());
                select(b.lt(a), b, a)
            }
            /// The larger of the two, without a branch.
            #[track_caller]
            pub fn max(self, other: impl IntoVal<T>) -> Val<T> {
                let (a, b) = (self.into_val(), other.into_val());
                select(b.gt(a), b, a)
            }
            /// `self` if it is between the two, else the nearer one, without a branch.
            #[track_caller]
            pub fn clamp(self, low: impl IntoVal<T>, high: impl IntoVal<T>) -> Val<T> {
                self.max(low).min(high)
            }
        }
    )*};
}
conversions!(Val Var);

/// `a` if `condition` is true, else `b`, without a branch: both are computed. [`if_else`](crate::if_else) computes one.
#[track_caller]
pub fn select<T: Scalar>(condition: impl IntoVal<bool>, a: impl IntoVal<T>, b: impl IntoVal<T>) -> Val<T> {
    let (condition, a, b) = (operand(condition), operand(a), operand(b));
    Val::from_raw(value(unsafe { sys::nautilus_build_select(current(), condition, a, b) }))
}
