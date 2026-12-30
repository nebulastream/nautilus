//! The types that compiled code computes with, and those a function takes.
use crate::context::{current, value};
use crate::slice::{Slice, SliceMut};
use crate::sys;
use crate::val::{Val, Var};

mod sealed {
    pub trait Sealed {}
}
pub(crate) use sealed::Sealed;

/// A type that a register holds: `bool`, the integers, `f32`, `f64`, and raw pointers.
///
/// # Safety
/// `TYPE` has the size and the calling convention of `Self`, and `Self` is valid for all-zero bits.
pub unsafe trait Scalar: Copy + Sealed + 'static {
    #[doc(hidden)]
    const TYPE: sys::NautilusType;
    #[doc(hidden)]
    #[track_caller]
    fn constant(self) -> sys::NautilusValue;
    #[doc(hidden)]
    fn into_word(self) -> sys::NautilusScalar;
    /// # Safety
    /// The word has the type `TYPE`, or the 64-bit integer type of the other sign.
    #[doc(hidden)]
    unsafe fn from_word(word: sys::NautilusScalar) -> Self;
}

/// A type with arithmetic: the integers and floats.
pub trait Number: Scalar {}
/// An integer.
pub trait Integer: Number + Bits {
    #[doc(hidden)]
    const SIGNED: bool;
    #[doc(hidden)]
    fn from_bits64(bits: u64) -> Self;
}
/// `f32` or `f64`.
pub trait Float: Number + Signed {}
/// A number that can be negative.
pub trait Signed: Number {}
/// A type with `&`, `|`, `^` and `!`: the integers and `bool`.
pub trait Bits: Scalar {}
/// A type that [`Val::cast`] converts: the numbers and `bool`.
pub trait Castable: Scalar {}

macro_rules! scalar {
    ($($type:ty => $constant:ident, $field:ident, $build:expr;)*) => {$(
        impl Sealed for $type {}
        // SAFETY: the C type of the constant
        unsafe impl Scalar for $type {
            const TYPE: sys::NautilusType = sys::$constant as sys::NautilusType;
            fn constant(self) -> sys::NautilusValue {
                let build: fn(sys::NautilusFunctionRef, $type) -> sys::NautilusValue = $build;
                build(current(), self)
            }
            fn into_word(self) -> sys::NautilusScalar {
                // SAFETY: zeros are a valid word of any type
                let mut word: sys::NautilusScalar = unsafe { std::mem::zeroed() };
                word.type_ = Self::TYPE;
                word.as_.$field = self as _;
                word
            }
            unsafe fn from_word(word: sys::NautilusScalar) -> Self {
                // SAFETY: the caller promises it
                unsafe { word.as_.$field as $type }
            }
        }
        impl Castable for $type {}
    )*};
}
macro_rules! integers {
    ($($type:ident => $constant:ident, $field:ident, $signed:literal;)*) => {
        // SAFETY of the calls: the function is being built
        scalar! {$(
            $type => $constant, $field, |f, x| unsafe { sys::nautilus_build_int(f, <$type as Scalar>::TYPE, x as i64) };
        )*}
        $(impl Number for $type {}
        impl Bits for $type {}
        impl Integer for $type {
            const SIGNED: bool = $signed;
            fn from_bits64(bits: u64) -> Self {
                bits as $type
            }
        })*
    };
}
integers! {
    i8 => NAUTILUS_TYPE_I8, i8_, true;
    i16 => NAUTILUS_TYPE_I16, i16_, true;
    i32 => NAUTILUS_TYPE_I32, i32_, true;
    i64 => NAUTILUS_TYPE_I64, i64_, true;
    isize => NAUTILUS_TYPE_I64, i64_, true;
    u8 => NAUTILUS_TYPE_U8, u8_, false;
    u16 => NAUTILUS_TYPE_U16, u16_, false;
    u32 => NAUTILUS_TYPE_U32, u32_, false;
    u64 => NAUTILUS_TYPE_U64, u64_, false;
    usize => NAUTILUS_TYPE_U64, u64_, false;
}
const _: () = assert!(size_of::<usize>() == 8, "Nautilus compiles for 64-bit machines");
scalar! {
    f32 => NAUTILUS_TYPE_F32, f32_, |f, x| unsafe { sys::nautilus_build_float(f, <f32 as Scalar>::TYPE, x.into()) };
    f64 => NAUTILUS_TYPE_F64, f64_, |f, x| unsafe { sys::nautilus_build_float(f, <f64 as Scalar>::TYPE, x) };
    bool => NAUTILUS_TYPE_BOOL, b, |f, x| unsafe { sys::nautilus_build_bool(f, x) };
}
impl Bits for bool {}
macro_rules! mark {
    ($($marker:ident: $($type:ty),*;)*) => { $($(impl $marker for $type {})*)* };
}
mark! {
    Number: f32, f64;
    Float: f32, f64;
    Signed: f32, f64, i8, i16, i32, i64, isize;
}

macro_rules! pointer {
    ($($type:ty),*) => {$(
        impl<T: 'static> Sealed for $type {}
        // SAFETY: a thin pointer is one of C
        unsafe impl<T: 'static> Scalar for $type {
            const TYPE: sys::NautilusType = sys::NAUTILUS_TYPE_PTR as sys::NautilusType;
            fn constant(self) -> sys::NautilusValue {
                // SAFETY: the function is being built
                unsafe { sys::nautilus_build_pointer(current(), self as *const _) }
            }
            fn into_word(self) -> sys::NautilusScalar {
                // SAFETY: zeros are a valid word of any type
                let mut word: sys::NautilusScalar = unsafe { std::mem::zeroed() };
                word.type_ = Self::TYPE;
                word.as_.ptr = self as *mut _;
                word
            }
            unsafe fn from_word(word: sys::NautilusScalar) -> Self {
                // SAFETY: the caller promises it
                unsafe { word.as_.ptr as $type }
            }
        }
    )*};
}
pointer!(*const T, *mut T);

/// The most parameters of a function.
pub(crate) const MAX_PARAMETERS: usize = 12;
const MAX_WORDS: usize = 2 * MAX_PARAMETERS;

/// The values of an argument list, or the words of one: a slice is two.
#[doc(hidden)]
pub struct List<T> {
    items: [std::mem::MaybeUninit<T>; MAX_WORDS],
    length: usize,
}
impl<T: Copy> List<T> {
    pub(crate) fn new() -> Self {
        List {
            items: [const { std::mem::MaybeUninit::uninit() }; MAX_WORDS],
            length: 0,
        }
    }
    #[inline]
    pub(crate) fn push(&mut self, item: T) {
        self.items[self.length].write(item);
        self.length += 1;
    }
    #[inline]
    pub(crate) fn as_slice(&self) -> &[T] {
        // SAFETY: the first `length` are written
        unsafe { std::slice::from_raw_parts(self.items.as_ptr().cast(), self.length) }
    }
}
pub(crate) type Values = List<sys::NautilusValue>;
pub(crate) type Words = List<sys::NautilusScalar>;

/// A type in the signature of a function: a [`Scalar`], [`Slice`] or [`SliceMut`].
pub trait Param: Sealed + Sized + 'static {
    /// What the body of the function gets.
    type Staged: Staged<Param = Self>;
    /// What the caller of the compiled function passes.
    type Host<'a>;
    /// How the calling convention of C sees it, if registers hold it.
    #[doc(hidden)]
    type Abi: Copy;
    /// Its machine types.
    #[doc(hidden)]
    const TYPES: &'static [sys::NautilusType];
    #[doc(hidden)]
    fn push(host: Self::Host<'_>, words: &mut Words);
    #[doc(hidden)]
    fn abi(host: Self::Host<'_>) -> Self::Abi;
}

/// A parameter that safe code can pass. A raw pointer is not one: nobody checks what compiled code does with it.
pub trait SafeParam: Param {}

/// The compiled form of a [`Param`]: [`Val`] of a scalar, or a slice.
pub trait Staged: Copy + Sealed {
    /// The type in the signature.
    type Param: Param<Staged = Self>;
    /// The next parameter of the function that is being built.
    ///
    /// # Safety
    /// The signature of the function has `Self::Param` at `index`. Machine types alone do not tell a slice of bytes from
    /// one of larger elements, whose length would be wrong.
    #[doc(hidden)]
    unsafe fn parameter(index: &mut u32) -> Self;
}

impl<T: Scalar> Param for T {
    type Staged = Val<T>;
    type Host<'a> = T;
    type Abi = T;
    const TYPES: &'static [sys::NautilusType] = &[T::TYPE];
    #[inline]
    fn push(host: T, words: &mut Words) {
        words.push(host.into_word());
    }
    #[inline]
    fn abi(host: T) -> T {
        host
    }
}
impl<T: Castable> SafeParam for T {}

/// The next parameter of the function that is being built.
pub(crate) fn next_parameter<T: Scalar>(index: &mut u32) -> Val<T> {
    let at = *index;
    *index += 1;
    // SAFETY: the function is being built
    Val::from_raw(value(unsafe { sys::nautilus_build_param(current(), at) }))
}
impl<T: Scalar> Sealed for Val<T> {}
impl<T: Scalar> Staged for Val<T> {
    type Param = T;
    unsafe fn parameter(index: &mut u32) -> Self {
        next_parameter(index)
    }
}

/// Something that staged code can use as a `T`: for a scalar, a constant, a [`Val`] or a [`Var`].
#[diagnostic::on_unimplemented(
    message = "`{Self}` cannot be used as a staged `{T}`",
    note = "convert a value with `.cast::<{T}>()`, and write a constant with its type, as in `1u32`"
)]
pub trait IntoVal<T: Param>: Sized {
    /// The value. That of a [`Var`] is the one it has now.
    fn into_val(self) -> T::Staged;
    #[doc(hidden)]
    fn push(self, values: &mut Values);
}

impl<T: Scalar> IntoVal<T> for T {
    #[track_caller]
    fn into_val(self) -> Val<T> {
        Val::from_raw(value(self.constant()))
    }
    #[track_caller]
    fn push(self, values: &mut Values) {
        values.push(value(self.constant()));
    }
}
impl<T: Scalar> IntoVal<T> for Val<T> {
    fn into_val(self) -> Val<T> {
        self
    }
    fn push(self, values: &mut Values) {
        values.push(self.raw());
    }
}
impl<T: Scalar> IntoVal<T> for Var<T> {
    #[track_caller]
    fn into_val(self) -> Val<T> {
        self.get()
    }
    fn push(self, values: &mut Values) {
        values.push(self.raw());
    }
}
impl<T: 'static> IntoVal<Slice<T>> for Slice<T> {
    fn into_val(self) -> Self {
        self
    }
    fn push(self, values: &mut Values) {
        values.push(self.as_ptr().raw());
        values.push(self.len().raw());
    }
}
impl<T: 'static> IntoVal<Slice<T>> for SliceMut<T> {
    fn into_val(self) -> Slice<T> {
        self.as_slice()
    }
    fn push(self, values: &mut Values) {
        IntoVal::<Slice<T>>::push(self.as_slice(), values);
    }
}
impl<T: 'static> IntoVal<SliceMut<T>> for SliceMut<T> {
    fn into_val(self) -> Self {
        self
    }
    fn push(self, values: &mut Values) {
        values.push(self.as_mut_ptr().raw());
        values.push(self.len().raw());
    }
}

/// The operand of an operation that takes one scalar.
#[track_caller]
pub(crate) fn operand<T: Scalar>(x: impl IntoVal<T>) -> sys::NautilusValue {
    let mut values = Values::new();
    x.push(&mut values);
    values.as_slice()[0]
}

/// What a function returns in its signature: a [`Scalar`], or `()`.
pub trait HostReturn: Sealed + Copy + 'static {
    /// What a call in staged code gives.
    type Staged: StagedReturn<Host = Self>;
    #[doc(hidden)]
    const RESULT: sys::NautilusType;
    #[doc(hidden)]
    fn staged(value: sys::NautilusValue) -> Self::Staged;
    /// # Safety
    /// The word has the type `RESULT`, or the 64-bit integer type of the other sign.
    #[doc(hidden)]
    unsafe fn from_result(word: sys::NautilusScalar) -> Self;
    #[doc(hidden)]
    fn zero() -> Self;
}
impl<T: Scalar> HostReturn for T {
    type Staged = Val<T>;
    const RESULT: sys::NautilusType = <T as Scalar>::TYPE;
    fn staged(value: sys::NautilusValue) -> Val<T> {
        Val::from_raw(value)
    }
    #[inline]
    unsafe fn from_result(word: sys::NautilusScalar) -> T {
        // SAFETY: the caller promises it
        unsafe { T::from_word(word) }
    }
    fn zero() -> T {
        // SAFETY: a scalar can be zero
        unsafe { std::mem::zeroed() }
    }
}
impl Sealed for () {}
impl HostReturn for () {
    type Staged = ();
    const RESULT: sys::NautilusType = sys::NAUTILUS_TYPE_VOID as sys::NautilusType;
    fn staged(_: sys::NautilusValue) {}
    #[inline]
    unsafe fn from_result(_: sys::NautilusScalar) {}
    fn zero() {}
}

/// What the body of a function returns: a [`Val`], or `()`.
#[diagnostic::on_unimplemented(
    message = "the body of a compiled function returns a `Val` or nothing, not `{Self}`",
    note = "`sum.get()` is the value of a `Var`, and `Val::from(1i64)` or `1i64.into()` that of a constant"
)]
pub trait StagedReturn: Sealed {
    /// The type in the signature.
    type Host: HostReturn;
    #[doc(hidden)]
    fn build(self);
}
impl<T: Scalar> StagedReturn for Val<T> {
    type Host = T;
    #[track_caller]
    fn build(self) {
        // SAFETY: the function is being built
        crate::context::status(unsafe { sys::nautilus_build_return(current(), self.raw()) });
    }
}
impl StagedReturn for () {
    type Host = ();
    #[track_caller]
    fn build(self) {
        // SAFETY: the function is being built
        crate::context::status(unsafe { sys::nautilus_build_return_void(current()) });
    }
}
