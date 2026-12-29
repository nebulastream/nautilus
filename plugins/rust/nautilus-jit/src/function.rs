//! Signatures, and the two forms of a function: one of a module that is being built, and a compiled one.
use crate::context::{current, current_module, reject, value};
use crate::error::{check, last_error, string_ref, text, Result};
use crate::executable::Loaded;
use crate::invoke::function_pointer;
use crate::sys;
use crate::types::{HostReturn, IntoVal, Param, SafeParam, Staged, StagedReturn, Values, Words};
use std::fmt;
use std::marker::PhantomData;
use std::sync::Arc;

/// The signature of a compiled function, written as a function pointer type: `fn(Slice<i64>, i64) -> i64`. Up to 12
/// parameters, each a [`Param`].
pub trait Signature: 'static {
    /// The result.
    type Return: HostReturn;
    #[doc(hidden)]
    fn parameters() -> Vec<sys::NautilusType>;
}

/// A Rust function or closure whose parameters are staged ([`Val`](crate::Val), [`Slice`](crate::Slice)): the body of a
/// compiled function. It runs once, when the function is built.
#[diagnostic::on_unimplemented(
    message = "`{Self}` is not the body of a compiled function",
    note = "its parameters have the types `Val<_>`, `Slice<_>` or `SliceMut<_>`, and it returns a `Val<_>` or nothing"
)]
pub trait StagedFunction<Args> {
    /// The signature of the compiled function.
    type Signature: Signature;
    /// Builds the function that is being built from the body.
    ///
    /// # Safety
    /// That function has the signature `Self::Signature`.
    #[doc(hidden)]
    unsafe fn build(&self);
}

/// A function of a [`Module`](crate::Module), which other functions of the module can [`call`](FunctionRef::call), and
/// which finds the compiled function in the [`Executable`](crate::Executable).
pub struct FunctionRef<S> {
    pub(crate) raw: sys::NautilusFunctionRef,
    pub(crate) module: u64,
    pub(crate) index: usize,
    pub(crate) signature: PhantomData<fn() -> S>,
}
// SAFETY: the pointer is used only while a function of the same module is being built, by the thread that has the module
unsafe impl<S> Send for FunctionRef<S> {}
unsafe impl<S> Sync for FunctionRef<S> {}
impl<S> Clone for FunctionRef<S> {
    fn clone(&self) -> Self {
        *self
    }
}
impl<S> Copy for FunctionRef<S> {}
impl<S> fmt::Debug for FunctionRef<S> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "FunctionRef<{}>(#{} of module {})",
            std::any::type_name::<S>(),
            self.index,
            self.module
        )
    }
}
impl<S> FunctionRef<S> {
    #[track_caller]
    pub(crate) fn raw_in_current_module(self) -> Option<sys::NautilusFunctionRef> {
        if self.module == current_module().id {
            return Some(self.raw);
        }
        reject("the function belongs to another module: `import` calls a function of a named module");
        None
    }
}
impl<S: Signature> FunctionRef<S> {
    /// The address of the compiled function in compiled code, for native functions that take a callback.
    #[track_caller]
    pub fn address(self) -> crate::ConstPtr<()> {
        crate::Val::from_raw(match self.raw_in_current_module() {
            // SAFETY: both functions are of the module that is being built
            Some(callee) => value(unsafe { sys::nautilus_build_function_address(current(), callee) }),
            None => sys::NautilusValue { id: 0, function: 0 },
        })
    }
}

/// A compiled function. It keeps the code alive, and can be called from any thread.
pub struct Function<S> {
    pub(crate) executable: Arc<Loaded>,
    pub(crate) callable: sys::NautilusCallableRef,
    pub(crate) signature: PhantomData<fn() -> S>,
}
// SAFETY: a callable is immutable, and any thread may call it (nautilus/c/common.h)
unsafe impl<S> Send for Function<S> {}
unsafe impl<S> Sync for Function<S> {}
impl<S> Clone for Function<S> {
    fn clone(&self) -> Self {
        Function {
            executable: self.executable.clone(),
            callable: self.callable,
            signature: PhantomData,
        }
    }
}
impl<S> fmt::Debug for Function<S> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Function<{}>({})", std::any::type_name::<S>(), self.name())
    }
}
impl<S> Function<S> {
    /// Its name in the module.
    pub fn name(&self) -> String {
        // SAFETY: the callable is alive
        unsafe { text(sys::nautilus_callable_name(self.callable)) }
    }
}
impl<S: Signature> Function<S> {
    /// The function as a plain function pointer, which is several times faster to call. It stays on the tier it was made
    /// from: with two tiers, ask for it after
    /// [`Executable::wait_for_promotion`](crate::Executable::wait_for_promotion).
    ///
    /// Fails with [`Error::MayThrow`](crate::Error::MayThrow) for a function that may throw, because there is nobody to
    /// report that to: one that divides integers by a value that may be zero, indexes a slice, or calls [`invoke`].
    ///
    /// [`invoke`]: crate::invoke
    pub fn direct(&self) -> Result<DirectFunction<S>> {
        let mut pointer: sys::NautilusFunctionPointer = None;
        // SAFETY: the executable and its callable are alive
        check(unsafe {
            let name = sys::nautilus_callable_name(self.callable);
            sys::nautilus_executable_function_pointer(self.executable.raw(), name, &mut pointer)
        })?;
        // SAFETY: the machine code of a function, as a data pointer
        let pointer = unsafe { std::mem::transmute::<sys::NautilusFunctionPointer, *const ()>(pointer) };
        check_registers(&S::parameters())?;
        Ok(DirectFunction {
            _executable: self.executable.clone(),
            pointer,
            signature: PhantomData,
        })
    }
}

/// A slice is passed as a structure of two words. In registers these are two arguments, as the compiled function expects
/// them; on the stack the rules differ.
fn check_registers(types: &[sys::NautilusType]) -> Result<()> {
    const REGISTERS: usize = if cfg!(target_arch = "x86_64") { 6 } else { 8 };
    let is_float = |&&t: &&i32| t == sys::NAUTILUS_TYPE_F32 as i32 || t == sys::NAUTILUS_TYPE_F64 as i32;
    let integers = types.len() - types.iter().filter(is_float).count();
    if cfg!(windows) || integers > REGISTERS {
        let has_slice = types.windows(2).any(|t| t == <crate::Slice<u8> as Param>::TYPES);
        if has_slice {
            let message = "a function with a slice whose arguments do not all fit into registers: use `call`";
            return Err(crate::Error::Unavailable(message.to_owned()));
        }
    }
    Ok(())
}

/// A compiled function that cannot throw, as a function pointer that keeps the code alive. See [`Function::direct`].
pub struct DirectFunction<S> {
    _executable: Arc<Loaded>,
    pointer: *const (),
    signature: PhantomData<fn() -> S>,
}
// SAFETY: code is immutable
unsafe impl<S> Send for DirectFunction<S> {}
unsafe impl<S> Sync for DirectFunction<S> {}
impl<S> Clone for DirectFunction<S> {
    fn clone(&self) -> Self {
        DirectFunction {
            _executable: self._executable.clone(),
            pointer: self.pointer,
            signature: PhantomData,
        }
    }
}
impl<S> fmt::Debug for DirectFunction<S> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "DirectFunction<{}>({:?})", std::any::type_name::<S>(), self.pointer)
    }
}
impl<S> DirectFunction<S> {
    /// The address of the code. It is valid while this object, or a clone of it, is alive. A slice is two arguments, a
    /// pointer and a `usize`.
    pub fn as_ptr(&self) -> *const () {
        self.pointer
    }
}

/// # Safety
/// The callable is alive, and has the parameters `words` and a result of type `R`.
#[inline]
pub(crate) unsafe fn call<R: HostReturn>(callable: sys::NautilusCallableRef, words: &Words) -> Result<R> {
    let arguments = words.as_slice();
    // SAFETY: zeros are a valid word; the rest is promised by the caller
    unsafe {
        let mut result: sys::NautilusScalar = std::mem::zeroed();
        let status = sys::nautilus_callable_call(callable, arguments.as_ptr(), arguments.len(), &mut result);
        if status == sys::NAUTILUS_OK as i32 {
            Ok(R::from_result(result))
        } else {
            Err(last_error())
        }
    }
}

/// Builds a call of a function that `make` calls.
#[track_caller]
pub(crate) fn staged_call<R: HostReturn>(
    values: Values,
    make: impl FnOnce(*const sys::NautilusValue, usize) -> sys::NautilusValue,
) -> R::Staged {
    let values = values.as_slice();
    R::staged(value(make(values.as_ptr(), values.len())))
}

macro_rules! signature {
    ($($name:ident $x:ident $argument:ident),*) => {
        impl<$($name: Param,)* R: HostReturn> Signature for fn($($name),*) -> R {
            type Return = R;
            fn parameters() -> Vec<sys::NautilusType> {
                let lists: &[&[sys::NautilusType]] = &[$($name::TYPES),*];
                lists.concat()
            }
        }

        impl<$($name: Staged,)* R: StagedReturn, F> StagedFunction<($($name,)*)> for F
        where
            F: Fn($($name),*) -> R,
        {
            type Signature = fn($($name::Param),*) -> R::Host;
            unsafe fn build(&self) {
                #[allow(unused_mut, unused_variables)]
                let mut index = 0;
                // SAFETY: the caller promises that these are the parameters
                $(let $x = unsafe { $name::parameter(&mut index) };)*
                self($($x),*).build();
            }
        }

        impl<$($name: Param,)* R: HostReturn> FunctionRef<fn($($name),*) -> R> {
            /// Calls the function in the code of another one of its module, or in its own.
            #[track_caller]
            #[allow(clippy::too_many_arguments)]
            pub fn call(self, $($x: impl IntoVal<$name>),*) -> R::Staged {
                #[allow(unused_mut)]
                let mut values = Values::new();
                $($x.push(&mut values);)*
                // SAFETY: both functions are of the module that is being built
                staged_call::<R>(values, |arguments, count| match self.raw_in_current_module() {
                    Some(callee) => unsafe { sys::nautilus_build_call(current(), callee, arguments, count) },
                    None => sys::NautilusValue { id: 0, function: 0 },
                })
            }
        }

        impl<$($name: SafeParam,)* R: HostReturn> Function<fn($($name),*) -> R> {
            /// Runs the compiled code, always that of the best tier there is.
            #[inline]
            #[allow(clippy::too_many_arguments)]
            pub fn call(&self, $($x: $name::Host<'_>),*) -> Result<R> {
                // SAFETY: the parameters are of types that safe code can pass
                unsafe { self.call_unchecked($($x),*) }
            }
        }
        impl<$($name: Param,)* R: HostReturn> Function<fn($($name),*) -> R> {
            /// [`call`](Self::call) for a function with raw pointers.
            ///
            /// # Safety
            /// The pointers are what the compiled function needs them to be.
            #[inline]
            #[allow(clippy::too_many_arguments)]
            pub unsafe fn call_unchecked(&self, $($x: $name::Host<'_>),*) -> Result<R> {
                #[allow(unused_mut)]
                let mut words = Words::new();
                $($name::push($x, &mut words);)*
                // SAFETY: the signature was checked when the function was found
                unsafe { call(self.callable, &words) }
            }
        }

        impl<$($name: SafeParam,)* R: HostReturn> DirectFunction<fn($($name),*) -> R> {
            /// Runs the compiled code.
            #[inline]
            #[allow(clippy::too_many_arguments)]
            pub fn call(&self, $($x: $name::Host<'_>),*) -> R {
                // SAFETY: the parameters are of types that safe code can pass
                unsafe { self.call_unchecked($($x),*) }
            }
        }
        impl<$($name: Param,)* R: HostReturn> DirectFunction<fn($($name),*) -> R> {
            /// [`call`](Self::call) for a function with raw pointers.
            ///
            /// # Safety
            /// The pointers are what the compiled function needs them to be.
            #[inline]
            #[allow(clippy::too_many_arguments)]
            pub unsafe fn call_unchecked(&self, $($x: $name::Host<'_>),*) -> R {
                // SAFETY: the compiled code has this signature, see `check_registers`
                unsafe {
                    let function: extern "C" fn($($name::Abi),*) -> R = std::mem::transmute(self.pointer);
                    function($($name::abi($x)),*)
                }
            }
        }

        impl<$($name: Param,)* R: HostReturn> Import<fn($($name),*) -> R> {
            /// Calls the function.
            #[track_caller]
            #[allow(clippy::too_many_arguments)]
            pub fn call(&self, $($x: impl IntoVal<$name>),*) -> R::Staged {
                #[allow(unused_mut)]
                let mut values = Values::new();
                $($x.push(&mut values);)*
                self.build::<R>(values)
            }
        }
    };
}
crate::for_each_arity!(signature);

enum Target {
    Module { module: String, throws: bool },
    Symbol,
    Address(*const ()),
}

/// A function that is not in the module: one of another module, or a native one that is known by its name or address.
pub struct Import<S> {
    target: Target,
    name: String,
    signature: PhantomData<fn() -> S>,
}
impl<S> fmt::Debug for Import<S> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Import<{}>({})", std::any::type_name::<S>(), self.name)
    }
}

/// The exported function `name` of the module that is named `module`, which the same engine must have compiled before.
/// The signature is checked when this module is compiled, as far as machine types go.
///
/// # Safety
/// The function has the signature `S`: a pointer and a number are not taken for a slice, for example.
pub unsafe fn import<S: Signature>(module: &str, name: &str) -> Import<S> {
    let target = Target::Module {
        module: module.to_owned(),
        throws: true,
    };
    Import {
        target,
        name: name.to_owned(),
        signature: PhantomData,
    }
}

/// The native function that the [`Symbols`](crate::Symbols) of the engine find for `name` when the module is compiled or
/// loaded.
///
/// # Safety
/// It has the C calling convention and the signature `S`, where a slice is a pointer and a `usize`. It does not unwind.
/// That holds for the function that any symbols have for the name with which the module is compiled or loaded.
pub unsafe fn symbol<S: Signature>(name: &str) -> Import<S> {
    Import {
        target: Target::Symbol,
        name: name.to_owned(),
        signature: PhantomData,
    }
}

/// The native function at `address`.
///
/// # Safety
/// As for [`symbol`].
pub unsafe fn native<S: Signature>(address: *const ()) -> Import<S> {
    Import {
        target: Target::Address(address),
        name: String::new(),
        signature: PhantomData,
    }
}

impl<S> Import<S> {
    /// Promises that a function of another module cannot throw, which the compile checks. The call is direct then.
    /// The check is strict: any integer division and any call of [`invoke`](crate::invoke) counts as one that can.
    pub fn no_throw(mut self) -> Self {
        if let Target::Module { throws, .. } = &mut self.target {
            *throws = false;
        }
        self
    }

    #[track_caller]
    fn build<R: HostReturn>(&self, values: Values) -> R::Staged {
        let name = string_ref(&self.name);
        // SAFETY: the function is being built, and who made the import promised the signature
        staged_call::<R>(values, |arguments, count| unsafe {
            match &self.target {
                Target::Module { module, throws } => {
                    let kind = if *throws {
                        sys::NAUTILUS_IMPORT_MAY_THROW
                    } else {
                        sys::NAUTILUS_IMPORT_NO_THROW
                    };
                    let module = string_ref(module);
                    sys::nautilus_build_call_imported(current(), module, name, kind as i32, R::RESULT, arguments, count)
                }
                Target::Symbol => sys::nautilus_build_call_symbol(current(), name, R::RESULT, arguments, count),
                Target::Address(address) => {
                    sys::nautilus_build_call_native(current(), function_pointer(*address), R::RESULT, arguments, count)
                }
            }
        })
    }
}
