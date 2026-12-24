//! The plugin `simd`: vectors as wide as those of the CPU.
//!
//! ```no_run
//! # use nautilus_jit::prelude::*;
//! use nautilus_jit::simd::{Vector, VectorVar};
//!
//! # fn main() -> nautilus_jit::Result<()> {
//! let dot = Engine::new()?.compile_fn(|a: Slice<f32>, b: Slice<f32>| {
//!     let (sums, rest) = (VectorVar::new(Vector::splat(0.0)), Var::new(0.0));
//!     a.for_each_vector(
//!         |i, a| sums.set(a.mul_add(b.get_vector(i), sums.get())),
//!         |i, a| rest.set(rest + a * b.get(i)),
//!     );
//!     sums.get().reduce_sum() + rest
//! })?;
//! # Ok(())
//! # }
//! ```
use super::raw_intrinsic;
use crate::control_flow::{for_, for_step, if_, Merge};
use crate::ptr::{stack_array, ConstPtr, Ptr};
use crate::slice::{Slice, SliceMut};
use crate::sys;
use crate::types::{operand, Integer, IntoVal, Number, Signed};
use crate::val::Val;
use std::fmt;
use std::ops;

/// The element of a vector: `f32`, `f64`, `i32` or `i64`.
pub trait Element: Number + Signed + crate::Castable {
    #[doc(hidden)]
    const NAME: &'static str;
}
macro_rules! element {
    ($($type:ident)*) => { $(impl Element for $type { const NAME: &'static str = stringify!($type); })* };
}
element!(f32 f64 i32 i64);
/// `f32` or `f64`.
pub trait FloatElement: Element + crate::Float {}
impl FloatElement for f32 {}
impl FloatElement for f64 {}

/// The number of elements in a vector, a power of two. It depends on the CPU that compiles, so an image with vectors is
/// for CPUs with vectors of the same width.
pub fn lanes<T: Element>() -> usize {
    // SAFETY: it takes no arguments
    unsafe { sys::nautilus_simd_vector_bytes() / size_of::<T>() }
}

#[track_caller]
fn call<T: Element>(operation: &str, arguments: &[sys::NautilusValue]) -> sys::NautilusValue {
    raw_intrinsic(&format!("simd.{operation}_{}x{}", T::NAME, lanes::<T>()), arguments)
}

/// A vector of [`lanes`] elements. It lives in the frame of the function, and like [`Val`] never changes.
#[must_use = "a value that nothing uses is computed for nothing"]
pub struct Vector<T>(Ptr<T>);
/// What a comparison of vectors gives: a `bool` for each element.
#[must_use = "a value that nothing uses is computed for nothing"]
pub struct Mask<T>(Vector<T>);
/// A vector that is changed in a loop or a branch.
pub struct VectorVar<T>(Ptr<T>);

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
                write!(f, "{}({:?})", stringify!($name), self.0)
            }
        }
    )*};
}
handle!(Vector Mask VectorVar);

impl<T: Element> Vector<T> {
    fn raw(self) -> sys::NautilusValue {
        self.0.raw()
    }
    /// What an operation returned: a pointer to memory that later operations use again, so the vector is copied out of
    /// it. A backend with instructions for vectors makes a register of both.
    #[track_caller]
    fn copied(result: sys::NautilusValue) -> Self {
        let slot = stack_array::<T>(lanes::<T>());
        call::<T>("store", &[slot.raw(), result]);
        Vector(slot)
    }
    #[track_caller]
    fn make(operation: &str, arguments: &[sys::NautilusValue]) -> Self {
        Vector::copied(call::<T>(operation, arguments))
    }
    #[track_caller]
    fn scalar(self, operation: &str) -> Val<T> {
        Val::from_raw(call::<T>(operation, &[self.raw()]))
    }

    /// `value` in every element.
    #[track_caller]
    pub fn splat(value: impl IntoVal<T>) -> Self {
        Vector::make("broadcast", &[operand(value)])
    }
    /// Reads the elements at `pointer`, which need not be aligned to the size of a vector.
    ///
    /// # Safety
    /// As for [`ConstPtr::load`](Val::load), for [`lanes`] elements.
    #[track_caller]
    pub unsafe fn load(pointer: impl Into<ConstPtr<T>>) -> Self {
        Vector::make("load", &[pointer.into().raw()])
    }
    /// Writes the elements to `pointer`.
    ///
    /// # Safety
    /// As for [`Ptr::store`](Val::store), for [`lanes`] elements.
    #[track_caller]
    pub unsafe fn store(self, pointer: Ptr<T>) {
        call::<T>("store", &[pointer.raw(), self.raw()]);
    }
    /// Reads `base[indices[i]]` for every element `i`.
    ///
    /// # Safety
    /// `indices` is valid for reading [`lanes`] elements, and `base` for reading each of those that they select.
    #[track_caller]
    pub unsafe fn gather(base: impl Into<ConstPtr<T>>, indices: impl Into<ConstPtr<i32>>) -> Self {
        Vector::make("gather", &[base.into().raw(), indices.into().raw()])
    }
    /// Writes every element `i` to `base[indices[i]]`.
    ///
    /// # Safety
    /// As for [`gather`](Self::gather), with a `base` that is valid for writing.
    #[track_caller]
    pub unsafe fn scatter(self, base: Ptr<T>, indices: impl Into<ConstPtr<i32>>) {
        call::<T>("scatter", &[base.raw(), indices.into().raw(), self.raw()]);
    }
    /// Writes the elements that `mask` selects one behind the other, and returns their number.
    ///
    /// # Safety
    /// `target` is valid for writing [`lanes`] elements, however many are selected.
    #[track_caller]
    pub unsafe fn compress_store(self, mask: Mask<T>, target: Ptr<T>) -> Val<usize> {
        let count = call::<T>("compress_store", &[target.raw(), mask.0.raw(), self.raw()]);
        Val::<i32>::from_raw(count).cast()
    }

    /// The element `index`, which the compiled code takes modulo the number of elements.
    #[track_caller]
    pub fn extract(self, index: impl IntoVal<i32>) -> Val<T> {
        let index = index.into_val() & (lanes::<T>() as i32 - 1);
        Val::from_raw(call::<T>("extract", &[self.raw(), index.raw()]))
    }
    /// The vector with another element `index`, taken modulo the number of elements.
    #[track_caller]
    pub fn replace(self, index: impl IntoVal<i32>, new: impl IntoVal<T>) -> Self {
        let index = index.into_val() & (lanes::<T>() as i32 - 1);
        Vector::make("insert", &[self.raw(), operand(new), index.raw()])
    }
    /// Element `i` is the element `indices[i]` of `self` followed by `other`.
    ///
    /// # Panics
    /// If there is not an index for each element, or one of them is not smaller than twice their number.
    #[track_caller]
    pub fn shuffle(self, other: Self, indices: &[i32]) -> Self {
        let lanes = lanes::<T>();
        assert_eq!(indices.len(), lanes, "the vector has {lanes} elements");
        assert!(
            indices.iter().all(|&i| 0 <= i && (i as usize) < 2 * lanes),
            "an index outside of both vectors"
        );
        let indices = crate::constant_slice(indices).as_ptr();
        Vector::make("shuffle", &[self.raw(), other.raw(), indices.raw()])
    }

    /// The sum of the elements.
    #[track_caller]
    pub fn reduce_sum(self) -> Val<T> {
        self.scalar("reduce_add")
    }
    /// The smallest element.
    #[track_caller]
    pub fn reduce_min(self) -> Val<T> {
        self.scalar("reduce_min")
    }
    /// The largest element.
    #[track_caller]
    pub fn reduce_max(self) -> Val<T> {
        self.scalar("reduce_max")
    }
    /// The absolute values.
    #[track_caller]
    pub fn abs(self) -> Self {
        Vector::make("abs", &[self.raw()])
    }
}
impl<T: FloatElement> Vector<T> {
    /// `self * a + b` with one rounding.
    #[track_caller]
    pub fn mul_add(self, a: impl IntoVector<T>, b: impl IntoVector<T>) -> Self {
        Vector::make("fma", &[self.raw(), a.into_vector().raw(), b.into_vector().raw()])
    }
}

/// The operand of an operation on vectors: a vector, a variable, or a number that stands for a vector of it.
pub trait IntoVector<T: Element> {
    /// The vector.
    fn into_vector(self) -> Vector<T>;
}
impl<T: Element> IntoVector<T> for Vector<T> {
    fn into_vector(self) -> Vector<T> {
        self
    }
}
impl<T: Element> IntoVector<T> for VectorVar<T> {
    #[track_caller]
    fn into_vector(self) -> Vector<T> {
        self.get()
    }
}
impl<T: Element> IntoVector<T> for Val<T> {
    #[track_caller]
    fn into_vector(self) -> Vector<T> {
        Vector::splat(self)
    }
}
impl<T: Element> IntoVector<T> for T {
    #[track_caller]
    fn into_vector(self) -> Vector<T> {
        Vector::splat(self)
    }
}

macro_rules! operators {
    ($($operator:ident $method:ident $name:literal $bound:path;)*) => {$(
        impl<T: Element + $bound, R: IntoVector<T>> ops::$operator<R> for Vector<T> {
            type Output = Vector<T>;
            #[track_caller]
            fn $method(self, other: R) -> Vector<T> {
                Vector::make($name, &[self.raw(), other.into_vector().raw()])
            }
        }
    )*};
}
operators! {
    Add add "add" Number;
    Sub sub "sub" Number;
    Mul mul "mul" Number;
    Div div "div" Number;
    BitAnd bitand "and" Integer;
    BitOr bitor "or" Integer;
    BitXor bitxor "xor" Integer;
    Shl shl "shl" Integer;
    Shr shr "shr" Integer;
}
impl<T: Element> ops::Neg for Vector<T> {
    type Output = Vector<T>;
    #[track_caller]
    fn neg(self) -> Vector<T> {
        Vector::make("neg", &[self.raw()])
    }
}

macro_rules! element_wise {
    ($($(#[$doc:meta])* $method:ident $name:literal -> $result:ident;)*) => {
        #[allow(clippy::should_implement_trait)]
        impl<T: Element> Vector<T> {$(
            $(#[$doc])*
            #[track_caller]
            pub fn $method(self, other: impl IntoVector<T>) -> $result<T> {
                element_wise!(@$result Vector::make($name, &[self.raw(), other.into_vector().raw()]))
            }
        )*}
    };
    (@Vector $vector:expr) => { $vector };
    (@Mask $vector:expr) => { Mask($vector) };
}
element_wise! {
    /// The smaller elements.
    min "min" -> Vector;
    /// The larger elements.
    max "max" -> Vector;
    /// Where `self == other`.
    eq "eq" -> Mask;
    /// Where `self != other`.
    ne "ne" -> Mask;
    /// Where `self < other`.
    lt "lt" -> Mask;
    /// Where `self <= other`.
    le "le" -> Mask;
    /// Where `self > other`.
    gt "gt" -> Mask;
    /// Where `self >= other`.
    ge "ge" -> Mask;
}

impl<T: Element> Mask<T> {
    /// The elements of `a` where the mask is true, and those of `b` where it is not.
    #[track_caller]
    pub fn select(self, a: impl IntoVector<T>, b: impl IntoVector<T>) -> Vector<T> {
        let (a, b) = (a.into_vector(), b.into_vector());
        Vector::make("blend", &[self.0.raw(), a.raw(), b.raw()])
    }
    /// How many elements are true.
    #[track_caller]
    pub fn count(self) -> Val<usize> {
        let one = Vector::splat(Val::<i32>::from(1).cast::<T>());
        let zero = Vector::splat(Val::<i32>::from(0).cast::<T>());
        self.select(one, zero).reduce_sum().cast()
    }
    /// Whether any element is true.
    #[track_caller]
    pub fn any(self) -> Val<bool> {
        self.count().ne(0)
    }
    /// Whether every element is true.
    #[track_caller]
    pub fn all(self) -> Val<bool> {
        self.count().eq(lanes::<T>())
    }
}
macro_rules! mask_operators {
    ($($operator:ident $method:ident $name:literal;)*) => {$(
        impl<T: Element> ops::$operator for Mask<T> {
            type Output = Mask<T>;
            #[track_caller]
            fn $method(self, other: Mask<T>) -> Mask<T> {
                Mask(Vector::make($name, &[self.0.raw(), other.0.raw()]))
            }
        }
    )*};
}
mask_operators! {
    BitAnd bitand "and";
    BitOr bitor "or";
    BitXor bitxor "xor";
}

impl<T: Element> VectorVar<T> {
    /// A variable that starts with `initial`.
    #[track_caller]
    pub fn new(initial: impl IntoVector<T>) -> Self {
        let variable = VectorVar(stack_array(lanes::<T>()));
        variable.set(initial);
        variable
    }
    /// The value that it has now.
    #[track_caller]
    pub fn get(self) -> Vector<T> {
        // SAFETY: the slot is ours, and written since `new`
        unsafe { Vector::load(self.0) }
    }
    /// Gives it another value.
    #[track_caller]
    pub fn set(self, new: impl IntoVector<T>) {
        // SAFETY: the slot is ours
        unsafe { new.into_vector().store(self.0) };
    }
    /// Gives it the value that `f` makes from the one it has.
    #[track_caller]
    pub fn update(self, f: impl FnOnce(Vector<T>) -> Vector<T>) {
        self.set(f(self.get()));
    }
}
/// The value of [`if_else`](crate::if_else) can be a vector.
impl<T: Element> Merge for Vector<T> {
    type Slot = VectorVar<T>;
    #[track_caller]
    fn slot() -> VectorVar<T> {
        VectorVar(stack_array(lanes::<T>()))
    }
    #[track_caller]
    fn put(self, slot: VectorVar<T>) {
        slot.set(self);
    }
    #[track_caller]
    fn take(slot: VectorVar<T>) -> Self {
        slot.get()
    }
}

macro_rules! slice_methods {
    ($($name:ident)*) => {$(
        /// With the plugin `simd`.
        impl<T: Element> $name<T> {
            /// The address of the elements from `index` on, which are checked to be [`lanes`](crate::simd::lanes).
            #[track_caller]
            fn vector_at(self, index: impl IntoVal<usize>) -> Val<usize> {
                let (index, lanes) = (index.into_val(), lanes::<T>());
                let bad = self.len().lt(lanes) | index.gt(self.len() - lanes);
                if_(bad.unlikely(), || {
                    let last = index + (lanes - 1);
                    // `last` can wrap around
                    let first_bad = crate::select(index.gt(last) | index.ge(self.len()), index, last);
                    let _ = self.at(first_bad);
                });
                index
            }
            /// The elements from `index` on. The function throws [`IndexOutOfBounds`](crate::IndexOutOfBounds) if they
            /// are not all there.
            #[track_caller]
            pub fn get_vector(self, index: impl IntoVal<usize>) -> Vector<T> {
                let index = self.vector_at(index);
                // SAFETY: all indices are checked, and the caller passed a slice
                unsafe { self.get_vector_unchecked(index) }
            }
            /// The elements from `index` on, which are not checked.
            ///
            /// # Safety
            /// Whenever the compiled code gets here, the elements are all there.
            #[track_caller]
            pub unsafe fn get_vector_unchecked(self, index: impl IntoVal<usize>) -> Vector<T> {
                let pointer = self.pointer().at(index.into_val().cast::<isize>());
                // SAFETY: the caller promises it
                unsafe { Vector::load(pointer) }
            }
            /// Runs `vector` with the index of its first element for every whole vector of the slice, and then `scalar`
            /// for each of the elements that are left. It needs no checks.
            #[track_caller]
            pub fn for_each_vector(
                self,
                vector: impl Fn(Val<usize>, Vector<T>),
                scalar: impl Fn(Val<usize>, Val<T>),
            ) {
                let lanes = lanes::<T>();
                let whole = self.len() & !(lanes - 1);
                // SAFETY: the indices are smaller than the length
                for_step(0, whole, lanes, |i| vector(i, unsafe { self.get_vector_unchecked(i) }));
                for_(whole, self.len(), |i| scalar(i, unsafe { self.get_unchecked(i) }));
            }
        }
    )*};
}
slice_methods!(Slice SliceMut);
impl<T: Element> SliceMut<T> {
    /// Writes the elements from `index` on. The function throws [`IndexOutOfBounds`](crate::IndexOutOfBounds) if they are
    /// not all there.
    #[track_caller]
    pub fn set_vector(self, index: impl IntoVal<usize>, new: impl IntoVector<T>) {
        let new = new.into_vector();
        let index = self.vector_at(index);
        // SAFETY: all indices are checked, and the caller passed a mutable slice
        unsafe { self.set_vector_unchecked(index, new) };
    }
    /// Writes the elements from `index` on, which are not checked.
    ///
    /// # Safety
    /// Whenever the compiled code gets here, the elements are all there.
    #[track_caller]
    pub unsafe fn set_vector_unchecked(self, index: impl IntoVal<usize>, new: impl IntoVector<T>) {
        let pointer = self.as_mut_ptr().at(index.into_val().cast::<isize>());
        // SAFETY: the caller promises it
        unsafe { new.into_vector().store(pointer) };
    }
}
