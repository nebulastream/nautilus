//! Calls of ordinary Rust functions from compiled code.
use crate::context::{current, status, value};
use crate::error::{raise, Payload, Raised};
use crate::sys;
use crate::types::{HostReturn, IntoVal, Scalar, Values};
use std::any::TypeId;
use std::collections::HashMap;
use std::error::Error as StdError;
use std::hash::{Hash, Hasher};
use std::panic::{catch_unwind, AssertUnwindSafe};
use std::sync::Mutex;

/// What a function that [`invoke`] calls may return: a [`Scalar`], `()`, or a `Result` of one with any error.
pub trait NativeReturn {
    /// What the compiled code gets.
    type Value: HostReturn;
    #[doc(hidden)]
    fn into_result(self) -> Result<Self::Value, Box<dyn StdError + Send + Sync>>;
}
impl<T: HostReturn> NativeReturn for T {
    type Value = T;
    fn into_result(self) -> Result<T, Box<dyn StdError + Send + Sync>> {
        Ok(self)
    }
}
impl<T: HostReturn, E: Into<Box<dyn StdError + Send + Sync>>> NativeReturn for Result<T, E> {
    type Value = T;
    fn into_result(self) -> Result<T, Box<dyn StdError + Send + Sync>> {
        self.map_err(Into::into)
    }
}

mod sealed {
    pub trait NativeFn<Args> {}
}

/// A Rust function that compiled code can call: a function, or a closure that captures nothing. `Args` is the tuple of
/// its parameters, which are [`Scalar`]s.
///
/// ```compile_fail
/// # use nautilus_jit::prelude::*;
/// let offset = 3;
/// let engine = Engine::new().unwrap();
/// // the compiled code cannot hold `offset`: pass it as an argument
/// engine.compile_fn(|x: Val<i64>| invoke(move |x: i64| x + offset, (x,)));
/// ```
///
/// The trait is sealed: the compiled code jumps to the address that it gives.
#[diagnostic::on_unimplemented(
    message = "compiled code cannot call `{Self}` with the parameters `{Args}`",
    note = "the parameters are numbers, `bool` and raw pointers; the result is one of them, nothing, or a `Result`"
)]
pub trait NativeFn<Args>: sealed::NativeFn<Args> + Copy + Send + Sync + 'static {
    /// What it returns.
    type Output: NativeReturn;
    /// The machine types that compiled code passes and gets, such as `fn(i64, bool) -> f64`.
    #[doc(hidden)]
    fn signature() -> String;
    /// Catches errors and panics.
    #[doc(hidden)]
    fn raising_shim() -> *const ();
    /// Aborts on a panic.
    #[doc(hidden)]
    fn plain_shim() -> *const ()
    where
        Self::Output: HostReturn;
}

/// The arguments of a call as a tuple, each of them a constant, a `Val` or a `Var`.
pub trait StagedArgs<Args> {
    #[doc(hidden)]
    fn values(self) -> Values;
}

/// The one address of a shim. A generic function can have several, one for each crate that uses it, but an address that a
/// [`Symbols`](crate::Symbols) gives a name to must be the one that the code calls.
fn canonical<Shim: 'static>(address: *const ()) -> *const () {
    static ADDRESSES: Mutex<Option<HashMap<TypeId, usize>>> = Mutex::new(None);
    let mut addresses = ADDRESSES.lock().unwrap_or_else(|poisoned| poisoned.into_inner());
    let known = addresses
        .get_or_insert_default()
        .entry(TypeId::of::<Shim>())
        .or_insert(address.expose_provenance());
    std::ptr::with_exposed_provenance(*known)
}

/// Makes the code of a shim differ from that of all others. The compiler merges functions with the same code, and an image
/// would then have the name of another function, which need not do the same in the program that loads it.
#[inline(always)]
fn distinct<Shim: 'static>() {
    struct Bits(u64);
    impl Hasher for Bits {
        fn write(&mut self, bytes: &[u8]) {
            for &byte in bytes {
                self.0 = self.0.rotate_left(8) ^ u64::from(byte);
            }
        }
        fn write_u64(&mut self, bits: u64) {
            self.0 ^= bits;
        }
        fn finish(&self) -> u64 {
            self.0
        }
    }
    let mut bits = Bits(0);
    TypeId::of::<Shim>().hash(&mut bits); // a constant after optimization
    std::hint::black_box(bits.finish());
}

fn guard<R: NativeReturn>(function: impl FnOnce() -> R) -> R::Value {
    let cause = match catch_unwind(AssertUnwindSafe(|| function().into_result())) {
        Ok(Ok(result)) => return result,
        Ok(Err(error)) => Raised::Error(error),
        Err(payload) => Raised::Panic(Payload(payload)),
    };
    // a `Display` that panics must not unwind either
    if catch_unwind(AssertUnwindSafe(|| raise(cause))).is_err() {
        std::process::abort();
    }
    R::Value::zero()
}

fn type_name(machine: sys::NautilusType) -> &'static str {
    match machine as u32 {
        sys::NAUTILUS_TYPE_VOID => "()",
        sys::NAUTILUS_TYPE_BOOL => "bool",
        sys::NAUTILUS_TYPE_I8 => "i8",
        sys::NAUTILUS_TYPE_I16 => "i16",
        sys::NAUTILUS_TYPE_I32 => "i32",
        sys::NAUTILUS_TYPE_I64 => "i64",
        sys::NAUTILUS_TYPE_U8 => "u8",
        sys::NAUTILUS_TYPE_U16 => "u16",
        sys::NAUTILUS_TYPE_U32 => "u32",
        sys::NAUTILUS_TYPE_U64 => "u64",
        sys::NAUTILUS_TYPE_F32 => "f32",
        sys::NAUTILUS_TYPE_F64 => "f64",
        sys::NAUTILUS_TYPE_PTR => "ptr",
        other => unreachable!("a native function with the type {other}"),
    }
}

struct Raising<F>(std::marker::PhantomData<F>);
struct Plain<F>(std::marker::PhantomData<F>);

macro_rules! native_function {
    ($($name:ident $x:ident $argument:ident),*) => {
        impl<$($name: Scalar,)* R: NativeReturn + 'static, F> sealed::NativeFn<($($name,)*)> for F
        where
            F: Fn($($name),*) -> R + Copy + Send + Sync + 'static,
        {
        }
        impl<$($name: Scalar,)* R: NativeReturn + 'static, F> NativeFn<($($name,)*)> for F
        where
            F: Fn($($name),*) -> R + Copy + Send + Sync + 'static,
        {
            type Output = R;
            fn signature() -> String {
                let parameters: &[&str] = &[$(type_name($name::TYPE)),*];
                let result = type_name(<R::Value as HostReturn>::RESULT);
                format!("fn({}) -> {result}", parameters.join(", "))
            }
            fn raising_shim() -> *const () {
                const { assert!(size_of::<F>() == 0, "compiled code calls functions and closures that capture nothing") };
                extern "C" fn shim<$($name: Scalar,)* R: NativeReturn, F: Fn($($name),*) -> R + 'static>(
                    $($x: $name),*
                ) -> R::Value {
                    distinct::<Raising<F>>();
                    // SAFETY: a value without size that is `Copy`, and that `invoke` was given one of
                    let function = unsafe { std::ptr::NonNull::<F>::dangling().as_ref() };
                    guard(|| function($($x),*))
                }
                canonical::<Raising<F>>(shim::<$($name,)* R, F> as extern "C" fn($($name),*) -> R::Value as *const ())
            }
            fn plain_shim() -> *const ()
            where
                R: HostReturn,
            {
                const { assert!(size_of::<F>() == 0, "compiled code calls functions and closures that capture nothing") };
                extern "C" fn shim<$($name: Scalar,)* R: HostReturn, F: Fn($($name),*) -> R + 'static>(
                    $($x: $name),*
                ) -> R {
                    distinct::<Plain<F>>();
                    // SAFETY: as above. A panic does not leave an `extern "C"` function: it aborts.
                    let function = unsafe { std::ptr::NonNull::<F>::dangling().as_ref() };
                    function($($x),*)
                }
                canonical::<Plain<F>>(shim::<$($name,)* R, F> as extern "C" fn($($name),*) -> R as *const ())
            }
        }
        impl<$($name: Scalar,)* $($argument: IntoVal<$name>,)*> StagedArgs<($($name,)*)> for ($($argument,)*) {
            #[track_caller]
            fn values(self) -> Values {
                #[allow(unused_mut)]
                let mut values = Values::new();
                let ($($x,)*) = self;
                $($x.push(&mut values);)*
                values
            }
        }
    };
}
crate::for_each_arity!(native_function);

pub(crate) fn function_pointer(address: *const ()) -> sys::NautilusFunctionPointer {
    // SAFETY: the address of a function, which the code calls with its own signature
    unsafe { std::mem::transmute::<*const (), sys::NautilusFunctionPointer>(address) }
}

/// Calls a function of this crate that may raise.
#[track_caller]
pub(crate) fn call_raising(shim: *const (), values: &[sys::NautilusValue]) {
    let void = sys::NAUTILUS_TYPE_VOID as i32;
    // SAFETY: the function is being built, here and below
    value(unsafe {
        sys::nautilus_build_call_native(current(), function_pointer(shim), void, values.as_ptr(), values.len())
    });
    status(unsafe { sys::nautilus_build_check_raised(current()) });
}

/// Calls the Rust function `function` with `arguments`, a tuple. If it returns an `Err` or panics, the compiled function
/// is left, and its call returns [`Error::Exception`](crate::Error::Exception) with that error or panic.
///
/// ```no_run
/// # use nautilus_jit::prelude::*;
/// fn parse(digit: u8) -> Result<i64, String> {
///     (digit as char).to_digit(10).map(i64::from).ok_or_else(|| format!("{digit} is no digit"))
/// }
/// fn digits(text: Slice<u8>) -> Val<i64> {
///     let number = Var::new(0i64);
///     text.for_each(|digit| number.set(number * 10 + invoke(parse, (digit,))));
///     number.get()
/// }
/// ```
#[track_caller]
pub fn invoke<Args, F: NativeFn<Args>>(
    function: F,
    arguments: impl StagedArgs<Args>,
) -> <<F::Output as NativeReturn>::Value as HostReturn>::Staged {
    let _ = function; // it has no state: the shim makes one of its own
    let arguments = arguments.values();
    let arguments = arguments.as_slice();
    let result = value(unsafe {
        sys::nautilus_build_call_native(
            current(),
            function_pointer(F::raising_shim()),
            <<F::Output as NativeReturn>::Value as HostReturn>::RESULT,
            arguments.as_ptr(),
            arguments.len(),
        )
    });
    status(unsafe { sys::nautilus_build_check_raised(current()) });
    <F::Output as NativeReturn>::Value::staged(result)
}

/// Calls a Rust function that does not fail. That saves the check behind the call, and the function that calls it can be
/// a [`DirectFunction`](crate::DirectFunction). A panic aborts the process.
#[track_caller]
pub fn invoke_no_throw<Args, F: NativeFn<Args>>(
    function: F,
    arguments: impl StagedArgs<Args>,
) -> <F::Output as HostReturn>::Staged
where
    F::Output: HostReturn,
{
    // SAFETY: nothing is promised
    unsafe { invoke_with(Guarantees::NONE, function, arguments) }
}

/// What a Rust function does not do, so that calls of it can be optimized. See [`invoke_with`].
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct Guarantees(u32);
impl Guarantees {
    /// Nothing is known.
    pub const NONE: Self = Guarantees(sys::NAUTILUS_GUARANTEE_NONE);
    /// It neither reads nor writes memory, and always returns: equal calls may be merged, moved or dropped.
    pub const PURE: Self = Guarantees(sys::NAUTILUS_GUARANTEE_PURE);
    /// It does not write memory, and always returns.
    pub const READ_ONLY: Self = Guarantees(sys::NAUTILUS_GUARANTEE_READ_ONLY);
    /// It does not read memory.
    pub const WRITE_ONLY: Self = Guarantees(sys::NAUTILUS_GUARANTEE_WRITE_ONLY);
    /// It accesses only memory that its arguments point to.
    pub const ARGUMENT_MEMORY_ONLY: Self = Guarantees(sys::NAUTILUS_GUARANTEE_ARGUMENT_MEMORY_ONLY);
}
impl std::ops::BitOr for Guarantees {
    type Output = Self;
    fn bitor(self, other: Self) -> Self {
        Guarantees(self.0 | other.0)
    }
}

/// [`invoke_no_throw`] for a function of which more is known.
///
/// # Safety
/// The function keeps the guarantees.
#[track_caller]
pub unsafe fn invoke_with<Args, F: NativeFn<Args>>(
    guarantees: Guarantees,
    function: F,
    arguments: impl StagedArgs<Args>,
) -> <F::Output as HostReturn>::Staged
where
    F::Output: HostReturn,
{
    let _ = function;
    let arguments = arguments.values();
    let arguments = arguments.as_slice();
    F::Output::staged(value(unsafe {
        sys::nautilus_build_call_native_guaranteed(
            current(),
            function_pointer(F::plain_shim()),
            guarantees.0,
            <F::Output as HostReturn>::RESULT,
            arguments.as_ptr(),
            arguments.len(),
        )
    }))
}
