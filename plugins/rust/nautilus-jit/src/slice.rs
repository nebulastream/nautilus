//! Slices of compiled code, which check their bounds.
use crate::control_flow::{for_, if_};
use crate::error::{raise, Raised};
use crate::invoke::call_raising;
use crate::sys;
use crate::types::{next_parameter, IntoVal, Param, SafeParam, Scalar, Sealed, Staged, Words};
use crate::val::Val;
use std::fmt;

/// `&[T]` in compiled code: a parameter of a function, or [`constant_slice`](crate::constant_slice).
pub struct Slice<T: 'static> {
    pointer: Val<*const T>,
    length: Val<usize>,
}
/// `&mut [T]` in compiled code.
pub struct SliceMut<T: 'static> {
    pointer: Val<*mut T>,
    length: Val<usize>,
}

/// An index that is not smaller than the length of its slice.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct IndexOutOfBounds {
    /// The index.
    pub index: usize,
    /// The length of the slice.
    pub length: usize,
}
impl fmt::Display for IndexOutOfBounds {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "index out of bounds: the length is {} but the index is {}",
            self.length, self.index
        )
    }
}
impl std::error::Error for IndexOutOfBounds {}

extern "C" fn out_of_bounds(index: usize, length: usize) {
    raise(Raised::Error(Box::new(IndexOutOfBounds { index, length })));
}

/// The two words of a slice, which the calling convention passes like two arguments while registers are left.
#[doc(hidden)]
#[repr(C)]
#[derive(Clone, Copy)]
pub struct SliceAbi {
    pointer: *const (),
    length: usize,
}

macro_rules! slice {
    ($($name:ident, $pointer:ident, $host:ty, $into_pointer:ident;)*) => {$(
        impl<T> Clone for $name<T> {
            fn clone(&self) -> Self {
                *self
            }
        }
        impl<T> Copy for $name<T> {}
        impl<T> fmt::Debug for $name<T> {
            fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
                write!(f, "{}({:?}, {:?})", stringify!($name), self.pointer, self.length)
            }
        }
        impl<T> Sealed for $name<T> {}
        impl<T> Param for $name<T> {
            type Staged = Self;
            type Host<'a> = $host;
            type Abi = SliceAbi;
            const TYPES: &'static [sys::NautilusType] =
                &[<*const T as Scalar>::TYPE, <usize as Scalar>::TYPE];
            #[inline]
            #[allow(unused_mut)]
            fn push(mut host: Self::Host<'_>, words: &mut Words) {
                words.push(host.$into_pointer().into_word());
                words.push(host.len().into_word());
            }
            #[inline]
            #[allow(unused_mut)]
            fn abi(mut host: Self::Host<'_>) -> SliceAbi {
                SliceAbi { pointer: host.$into_pointer() as *const (), length: host.len() }
            }
        }
        impl<T> SafeParam for $name<T> {}
        impl<T> Staged for $name<T> {
            type Param = Self;
            unsafe fn parameter(index: &mut u32) -> Self {
                $name { pointer: next_parameter(index), length: next_parameter(index) }
            }
        }

        impl<T> $name<T> {
            /// The number of elements.
            pub fn len(self) -> Val<usize> {
                self.length
            }
            #[cfg(feature = "simd")]
            pub(crate) fn pointer(self) -> Val<*$pointer T> {
                self.pointer
            }
            /// Whether there is no element.
            #[track_caller]
            pub fn is_empty(self) -> Val<bool> {
                self.length.eq(0)
            }
            /// The address of the element `index`, which is checked: the function throws [`IndexOutOfBounds`] if there
            /// is no such element.
            #[track_caller]
            pub fn at(self, index: impl IntoVal<usize>) -> Val<*$pointer T> {
                let index = index.into_val();
                if_(index.ge(self.length).unlikely(), || {
                    call_raising(out_of_bounds_address(), &[index.raw(), self.length.raw()]);
                });
                self.pointer.at(index.cast::<isize>())
            }
        }
        impl<T: Scalar> $name<T> {
            /// The element `index`. The function throws [`IndexOutOfBounds`] if there is none.
            #[track_caller]
            pub fn get(self, index: impl IntoVal<usize>) -> Val<T> {
                // SAFETY: the index is checked, and the caller passed a slice
                unsafe { self.at(index).load() }
            }
            /// The element `index`, which is not checked.
            ///
            /// # Safety
            /// Whenever the compiled code gets here, the index is smaller than the length.
            #[track_caller]
            pub unsafe fn get_unchecked(self, index: impl IntoVal<usize>) -> Val<T> {
                // SAFETY: the caller promises it
                unsafe { self.pointer.at(index.into_val().cast::<isize>()).load() }
            }
            /// Runs `body` for every element. It needs no checks.
            #[track_caller]
            pub fn for_each(self, body: impl Fn(Val<T>)) {
                self.for_each_indexed(|_, element| body(element));
            }
            /// Runs `body` for every index and element.
            #[track_caller]
            pub fn for_each_indexed(self, body: impl Fn(Val<usize>, Val<T>)) {
                // SAFETY: the index runs up to the length
                for_(0, self.length, |i| body(i, unsafe { self.get_unchecked(i) }));
            }
        }
    )*};
}
slice! {
    Slice, const, &'a [T], as_ptr;
    SliceMut, mut, &'a mut [T], as_mut_ptr;
}

impl<T> Slice<T> {
    pub(crate) fn from_parts(pointer: Val<*const T>, length: Val<usize>) -> Self {
        Slice { pointer, length }
    }
    /// The slice of `length` elements at `pointer`.
    ///
    /// # Safety
    /// While the compiled code uses it, it is what [`std::slice::from_raw_parts`] accepts.
    pub unsafe fn from_raw_parts(pointer: Val<*const T>, length: Val<usize>) -> Self {
        Slice { pointer, length }
    }
    /// The address of the first element.
    pub fn as_ptr(self) -> Val<*const T> {
        self.pointer
    }
}
impl<T> SliceMut<T> {
    /// The slice of `length` elements at `pointer`.
    ///
    /// # Safety
    /// While the compiled code uses it, it is what [`std::slice::from_raw_parts_mut`] accepts.
    pub unsafe fn from_raw_parts(pointer: Val<*mut T>, length: Val<usize>) -> Self {
        SliceMut { pointer, length }
    }
    /// The address of the first element.
    pub fn as_mut_ptr(self) -> Val<*mut T> {
        self.pointer
    }
    /// The slice for reading.
    pub fn as_slice(self) -> Slice<T> {
        Slice {
            pointer: self.pointer.cast_const(),
            length: self.length,
        }
    }
}
impl<T: Scalar> SliceMut<T> {
    /// Writes the element `index`. The function throws [`IndexOutOfBounds`] if there is none.
    #[track_caller]
    pub fn set(self, index: impl IntoVal<usize>, new: impl IntoVal<T>) {
        let new = new.into_val();
        // SAFETY: the index is checked, and the caller passed a mutable slice
        unsafe { self.at(index).store(new) };
    }
    /// Writes the element `index`, which is not checked.
    ///
    /// # Safety
    /// Whenever the compiled code gets here, the index is smaller than the length.
    #[track_caller]
    pub unsafe fn set_unchecked(self, index: impl IntoVal<usize>, new: impl IntoVal<T>) {
        // SAFETY: the caller promises it
        unsafe { self.pointer.at(index.into_val().cast::<isize>()).store(new) };
    }
    /// Replaces every element by what `f` makes of it.
    #[track_caller]
    pub fn map_in_place(self, f: impl Fn(Val<T>) -> Val<T>) {
        // SAFETY: the index runs up to the length
        self.for_each_indexed(|i, element| unsafe { self.set_unchecked(i, f(element)) });
    }
}

pub(crate) fn out_of_bounds_address() -> *const () {
    out_of_bounds as extern "C" fn(usize, usize) as *const ()
}
