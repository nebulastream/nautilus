//! Memory: pointers, fields, stack slots and constant data.
use crate::context::{current, reject, status, value};
use crate::slice::Slice;
use crate::sys;
use crate::types::{operand, Castable, IntoVal, Scalar};
use crate::val::Val;

/// A pointer that compiled code reads and writes through.
pub type Ptr<T> = Val<*mut T>;
/// A pointer that compiled code reads through.
pub type ConstPtr<T> = Val<*const T>;

#[track_caller]
fn offset<P: Scalar>(pointer: sys::NautilusValue, bytes: sys::NautilusValue) -> Val<P> {
    // SAFETY: the function is being built, here and below
    Val::from_raw(value(unsafe { sys::nautilus_build_offset(current(), pointer, bytes) }))
}

macro_rules! pointer {
    ($($pointer:ident)*) => {$(
        impl<T: 'static> Val<*$pointer T> {
            /// The address of the element `index`. Computing an address is safe, also one outside of the object.
            #[track_caller]
            pub fn at(self, index: impl IntoVal<isize>) -> Self {
                offset(self.raw(), (index.into_val() * size_of::<T>() as isize).raw())
            }
            /// The address `bytes` behind this one.
            #[track_caller]
            pub fn byte_add(self, bytes: impl IntoVal<isize>) -> Self {
                offset(self.raw(), operand(bytes))
            }
            /// The same address as that of a `U`.
            pub fn cast_ptr<U: 'static>(self) -> Val<*$pointer U> {
                Val::from_raw(self.raw())
            }
            /// Whether it is null.
            #[track_caller]
            pub fn is_null(self) -> Val<bool> {
                self.eq(std::ptr::null_mut::<T>() as *$pointer T)
            }
            /// The address as a number.
            #[track_caller]
            pub fn addr(self) -> Val<usize> {
                Val::from_raw(value(unsafe {
                    sys::nautilus_build_cast(current(), self.raw(), <usize as Scalar>::TYPE)
                }))
            }
        }
        impl<T: Scalar> Val<*$pointer T> {
            /// Reads the value.
            ///
            /// # Safety
            /// Whenever the compiled code gets here, the pointer is valid for reading a `T`, as for
            /// [`std::ptr::read_unaligned`], and no other thread is writing it.
            #[track_caller]
            pub unsafe fn load(self) -> Val<T> {
                Val::from_raw(value(unsafe { sys::nautilus_build_load(current(), T::TYPE, self.raw()) }))
            }
        }
    )*};
}
pointer!(const mut);

impl<T: 'static> Val<*mut T> {
    /// The pointer for reading.
    pub fn cast_const(self) -> Val<*const T> {
        Val::from_raw(self.raw())
    }
}
impl<T: Scalar> Val<*mut T> {
    /// Writes the value.
    ///
    /// # Safety
    /// Whenever the compiled code gets here, the pointer is valid for writing a `T`, as for
    /// [`std::ptr::write_unaligned`], and no other thread is accessing it.
    #[track_caller]
    pub unsafe fn store(self, new: impl IntoVal<T>) {
        let new = operand(new);
        status(unsafe { sys::nautilus_build_store(current(), self.raw(), new) });
    }
}

impl<T: 'static> Val<*mut T> {
    #[track_caller]
    fn core(self, name: &str, second: sys::NautilusValue, count: impl IntoVal<usize>) {
        let bytes = count.into_val() * size_of::<T>();
        crate::plugins::raw_intrinsic(name, &[self.raw(), second, bytes.raw()]);
    }
    /// Copies `count` elements from `source` to here, as `memmove` does.
    ///
    /// # Safety
    /// As for [`std::ptr::copy`], without the need for alignment.
    #[track_caller]
    pub unsafe fn copy_from(self, source: impl Into<ConstPtr<T>>, count: impl IntoVal<usize>) {
        self.core("core.memmove", source.into().raw(), count);
    }
    /// Copies `count` elements from `source` to here, as `memcpy` does.
    ///
    /// # Safety
    /// As for [`std::ptr::copy_nonoverlapping`], without the need for alignment.
    #[track_caller]
    pub unsafe fn copy_from_nonoverlapping(self, source: impl Into<ConstPtr<T>>, count: impl IntoVal<usize>) {
        self.core("core.memcpy", source.into().raw(), count);
    }
    /// Sets every byte of `count` elements to `byte`.
    ///
    /// # Safety
    /// As for [`std::ptr::write_bytes`], without the need for alignment.
    #[track_caller]
    pub unsafe fn write_bytes(self, byte: impl IntoVal<u8>, count: impl IntoVal<usize>) {
        self.core("core.memset", byte.into_val().cast::<i32>().raw(), count);
    }
}

#[doc(hidden)]
pub trait PointerTo<T> {
    type To<U: 'static>;
    fn field<U: 'static>(self, bytes: usize, of: fn(*const T) -> *const U) -> Self::To<U>;
}
macro_rules! pointer_to {
    ($($pointer:ident)*) => {$(
        impl<T: 'static> PointerTo<T> for Val<*$pointer T> {
            type To<U: 'static> = Val<*$pointer U>;
            #[track_caller]
            fn field<U: 'static>(self, bytes: usize, _: fn(*const T) -> *const U) -> Val<*$pointer U> {
                self.byte_add(bytes as isize).cast_ptr()
            }
        }
    )*};
}
pointer_to!(const mut);

/// The pointer to a field: `field!(row, Row.price)`, `field!(row, Row.position.0)`. It checks nothing at run time and
/// reads nothing: `unsafe { field!(row, Row.price).load() }` does.
#[macro_export]
macro_rules! field {
    ($pointer:expr, $type:ident . $($field:tt).+) => {
        $crate::__private::PointerTo::<$type>::field(
            $pointer,
            ::core::mem::offset_of!($type, $($field).+),
            // never called: it only names the type of the field
            |object| unsafe { &raw const (*object).$($field).+ },
        )
    };
}

/// Memory for a `T` in the frame of the compiled function, uninitialized. There is one per call of the function, also if
/// this is in a loop.
#[track_caller]
pub fn stack_slot<T: 'static>() -> Ptr<T> {
    stack_array(1)
}

/// Memory for `length` elements in the frame of the compiled function, uninitialized. `length` is a constant of the
/// compiled code.
#[track_caller]
pub fn stack_array<T: 'static>(length: usize) -> Ptr<T> {
    let bytes = size_of::<T>()
        .checked_mul(length)
        .and_then(|bytes| u32::try_from(bytes).ok());
    if bytes.is_none() {
        reject("a stack slot of 4 GiB or more");
    }
    if align_of::<T>() > 16 {
        reject("a stack slot with an alignment of more than 16 bytes");
        return Val::from_raw(sys::NautilusValue { id: 0, function: 0 });
    }
    let bytes = bytes.unwrap_or(1).max(1);
    Val::from_raw(value(unsafe {
        sys::nautilus_build_alloca(current(), bytes, align_of::<T>() as u32)
    }))
}

/// A read-only copy of `values` that belongs to the module, such as a lookup table.
#[track_caller]
pub fn constant_slice<T: Castable>(values: &[T]) -> Slice<T> {
    let pointer = if values.is_empty() {
        Val::from(std::ptr::null::<T>())
    } else {
        let align = align_of::<T>() as u32;
        Val::from_raw(value(unsafe {
            sys::nautilus_build_data(current(), values.as_ptr().cast(), size_of_val(values), align)
        }))
    };
    Slice::from_parts(pointer, Val::from(values.len()))
}
