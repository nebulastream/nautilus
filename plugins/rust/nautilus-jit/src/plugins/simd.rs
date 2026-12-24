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
use super::extension::{assign, constant, extension_type, operation, variable};
use super::raw_intrinsic;
use crate::control_flow::{for_, for_step, if_, Merge};
use crate::ptr::{ConstPtr, Ptr};
use crate::slice::{Slice, SliceMut};
use crate::sys;
use crate::types::{operand, Integer, IntoVal, Number, Scalar, Signed};
use crate::val::Val;
use std::fmt;
use std::marker::PhantomData;
use std::ops;

/// The element of a vector: `f32`, `f64`, `i32` or `i64`.
pub trait Element: Number + Signed + crate::Castable {
    #[doc(hidden)]
    const NAME: &'static str;
    #[doc(hidden)]
    const IS_INTEGER: bool;
}
macro_rules! element {
    ($($type:ident $is_integer:literal)*) => {$(
        impl Element for $type {
            const NAME: &'static str = stringify!($type);
            const IS_INTEGER: bool = $is_integer;
        }
    )*};
}
element!(f32 false f64 false i32 true i64 true);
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

fn name_of<T: Element>(operation: &str) -> String {
    format!("simd.{operation}_{}x{}", T::NAME, lanes::<T>())
}
#[track_caller]
fn call<T: Element, R: Scalar>(name: &str, operands: &[sys::NautilusValue]) -> Val<R> {
    Val::from_raw(operation(&name_of::<T>(name), R::TYPE, operands))
}
/// An operation without a result.
#[track_caller]
fn write<T: Element>(name: &str, operands: &[sys::NautilusValue]) {
    operation(
        &name_of::<T>(name),
        sys::NAUTILUS_TYPE_VOID as sys::NautilusType,
        operands,
    );
}
#[track_caller]
fn vector_type<T: Element>() -> sys::NautilusType {
    extension_type(&format!("simd.vec<{},{}>", T::NAME, lanes::<T>()))
}

/// A vector of [`lanes`] elements, which like a [`Val`] never changes.
#[must_use = "a value that nothing uses is computed for nothing"]
pub struct Vector<T>(sys::NautilusValue, PhantomData<*const T>);
/// What a comparison of vectors gives: a `bool` for each element.
#[must_use = "a value that nothing uses is computed for nothing"]
pub struct Mask<T>(Vector<T>);
/// A vector that is changed in a loop or a branch.
pub struct VectorVar<T>(sys::NautilusValue, PhantomData<*const T>);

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
                write!(f, concat!(stringify!($name), "<{}>(%{})"), std::any::type_name::<T>(), self.raw().id)
            }
        }
    )*};
}
handle!(Vector Mask VectorVar);

impl<T> Vector<T> {
    fn raw(self) -> sys::NautilusValue {
        self.0
    }
    fn from_raw(raw: sys::NautilusValue) -> Self {
        Vector(raw, PhantomData)
    }
}
impl<T: Element> Vector<T> {
    #[track_caller]
    fn make(name: &str, operands: &[sys::NautilusValue]) -> Self {
        Vector::from_raw(operation(&name_of::<T>(name), vector_type::<T>(), operands))
    }
    #[track_caller]
    fn quotient(self, divisor: Self) -> Self {
        let operands = [self.raw(), divisor.raw()];
        if T::IS_INTEGER {
            // it may throw, which an operation must not
            Vector::from_raw(raw_intrinsic(&name_of::<T>("div"), &operands))
        } else {
            Vector::make("div", &operands)
        }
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
        write::<T>("store", &[pointer.raw(), self.raw()]);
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
        write::<T>("scatter", &[base.raw(), indices.into().raw(), self.raw()]);
    }
    /// Writes the elements that `mask` selects one behind the other, and returns their number.
    ///
    /// # Safety
    /// `target` is valid for writing [`lanes`] elements, however many are selected.
    #[track_caller]
    pub unsafe fn compress_store(self, mask: Mask<T>, target: Ptr<T>) -> Val<usize> {
        call::<T, i32>("compress_store", &[target.raw(), mask.raw(), self.raw()]).cast()
    }

    /// The element `index`, which the compiled code takes modulo the number of elements.
    #[track_caller]
    pub fn extract(self, index: impl IntoVal<i32>) -> Val<T> {
        let index = index.into_val() & (lanes::<T>() as i32 - 1);
        call::<T, T>("extract", &[self.raw(), index.raw()])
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
        // the operation takes them as a constant vector, of integers as wide as the elements
        let indices = if size_of::<T>() == 4 {
            let bytes: Vec<u8> = indices.iter().flat_map(|i| i.to_ne_bytes()).collect();
            constant(vector_type::<i32>(), &bytes)
        } else {
            let bytes: Vec<u8> = indices.iter().flat_map(|&i| i64::from(i).to_ne_bytes()).collect();
            constant(vector_type::<i64>(), &bytes)
        };
        Vector::make("shuffle", &[self.raw(), other.raw(), indices])
    }

    /// The sum of the elements.
    #[track_caller]
    pub fn reduce_sum(self) -> Val<T> {
        call::<T, T>("reduce_add", &[self.raw()])
    }
    /// The smallest element.
    #[track_caller]
    pub fn reduce_min(self) -> Val<T> {
        call::<T, T>("reduce_min", &[self.raw()])
    }
    /// The largest element.
    #[track_caller]
    pub fn reduce_max(self) -> Val<T> {
        call::<T, T>("reduce_max", &[self.raw()])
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
    BitAnd bitand "and" Integer;
    BitOr bitor "or" Integer;
    BitXor bitxor "xor" Integer;
    Shl shl "shl" Integer;
    Shr shr "shr" Integer;
}
impl<T: Element, R: IntoVector<T>> ops::Div<R> for Vector<T> {
    type Output = Vector<T>;
    #[track_caller]
    fn div(self, other: R) -> Vector<T> {
        self.quotient(other.into_vector())
    }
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
        Vector::make("blend", &[self.raw(), a.raw(), b.raw()])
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
                Mask(Vector::make($name, &[self.raw(), other.raw()]))
            }
        }
    )*};
}
mask_operators! {
    BitAnd bitand "and";
    BitOr bitor "or";
    BitXor bitxor "xor";
}

impl<T> Mask<T> {
    fn raw(self) -> sys::NautilusValue {
        self.0.raw()
    }
}
impl<T> VectorVar<T> {
    fn raw(self) -> sys::NautilusValue {
        self.0
    }
}
impl<T: Element> VectorVar<T> {
    /// A variable that starts with `initial`.
    #[track_caller]
    pub fn new(initial: impl IntoVector<T>) -> Self {
        VectorVar(variable(initial.into_vector().raw()), PhantomData)
    }
    /// The value that it has now.
    #[track_caller]
    pub fn get(self) -> Vector<T> {
        Vector::from_raw(variable(self.0))
    }
    /// Gives it another value.
    #[track_caller]
    pub fn set(self, new: impl IntoVector<T>) {
        assign(self.0, new.into_vector().raw());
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
        // both arms assign to it, so nothing ever sees this
        let zeros = vec![0; size_of::<T>() * lanes::<T>()];
        VectorVar::new(Vector::from_raw(constant(vector_type::<T>(), &zeros)))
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
