//! Compiled modules.
use crate::aot::{AotOptions, Object};
use crate::context::Shared;
use crate::error::{last_error, owned_text, string_ref, text, Error, Result};
use crate::function::{Function, FunctionRef, Signature};
use crate::image::Image;
use crate::module::Declared;
use crate::symbols::{namer, Symbols};
use crate::sys;
use crate::types::HostReturn;
use std::any::TypeId;
use std::fmt;
use std::marker::PhantomData;
use std::sync::Arc;
use std::time::Duration;

/// The compiled code, and what it refers to.
pub(crate) struct Loaded {
    raw: sys::NautilusExecutableRef,
    /// The module it was made from, and its functions; 0 and none for an image.
    module: u64,
    functions: Vec<Declared>,
    // dropped after the code
    _keep: Vec<Shared>,
}
// SAFETY: an executable may be used from several threads at once (nautilus/c/common.h)
unsafe impl Send for Loaded {}
unsafe impl Sync for Loaded {}
impl Loaded {
    /// # Safety
    /// The executable is one that nobody else disposes.
    pub(crate) unsafe fn new(
        raw: sys::NautilusExecutableRef,
        keep: Vec<Shared>,
        module: u64,
        functions: Vec<Declared>,
    ) -> Self {
        Loaded {
            raw,
            module,
            functions,
            _keep: keep,
        }
    }
    pub(crate) fn raw(&self) -> sys::NautilusExecutableRef {
        self.raw
    }
}
impl Drop for Loaded {
    fn drop(&mut self) {
        // SAFETY: it is ours
        unsafe { sys::nautilus_executable_dispose(self.raw) };
    }
}

/// How far an executable is on its way to the second tier.
#[derive(Clone, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub enum Promotion {
    /// There is one tier, or nothing has asked for the second one yet.
    None,
    /// It is waiting for a compiler thread.
    Queued,
    /// It is being compiled.
    Running,
    /// The optimized code runs.
    Done,
    /// It did not work out, for this reason; the code of the first tier stays.
    Failed(String),
}

/// A compiled module. It is cheap to clone, and can be used from several threads. It does not need the [`Module`] or the
/// engine any more.
///
/// [`Module`]: crate::Module
#[derive(Clone)]
pub struct Executable(pub(crate) Arc<Loaded>);
impl fmt::Debug for Executable {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_tuple("Executable").field(&self.function_names()).finish()
    }
}

impl Executable {
    /// The compiled form of a function of the module.
    ///
    /// # Panics
    /// If the function belongs to another module, or is an
    /// [`internal_function`](crate::Module::internal_function).
    pub fn function<S: Signature>(&self, function: &FunctionRef<S>) -> Function<S> {
        assert!(
            function.module == self.0.module,
            "{function:?} is not of the module that was compiled"
        );
        let name = &self.0.functions[function.index].name;
        self.typed(name)
            .unwrap_or_else(|_| panic!("`{name}` is an internal function of the module"))
    }

    /// The exported function `name`. The signature is checked.
    pub fn find<S: Signature>(&self, name: &str) -> Result<Function<S>> {
        let mismatch = |found: String| Error::Signature {
            function: name.to_owned(),
            expected: std::any::type_name::<S>().to_owned(),
            found,
        };
        // the exact signature is known, except for a loaded image
        if let Some(function) = self.0.functions.iter().find(|function| *function.name == *name) {
            if function.signature != TypeId::of::<S>() {
                return Err(mismatch(function.signature_name.to_owned()));
            }
            return self.typed(name);
        }
        let function = self.typed::<S>(name)?;
        let callable = function.callable;
        // SAFETY: the callable is alive
        let (parameters, result, any_sign) = unsafe {
            let count = sys::nautilus_callable_param_count(callable);
            let parameters: Vec<_> = (0..count).map(|i| sys::nautilus_callable_param(callable, i)).collect();
            (
                parameters,
                sys::nautilus_callable_result(callable),
                sys::nautilus_callable_any_sign(callable),
            )
        };
        // both 64-bit integers are an I64 there
        let normalized = |&t: &i32| match t as u32 {
            sys::NAUTILUS_TYPE_U64 if any_sign => sys::NAUTILUS_TYPE_I64 as i32,
            _ => t,
        };
        let same = parameters
            .iter()
            .map(normalized)
            .eq(S::parameters().iter().map(normalized))
            && normalized(&result) == normalized(&<S::Return as HostReturn>::RESULT);
        if same {
            Ok(function)
        } else {
            Err(mismatch(format!("machine types {parameters:?} -> {result}")))
        }
    }

    /// Finds a function without checking its signature.
    fn typed<S>(&self, name: &str) -> Result<Function<S>> {
        // SAFETY: the executable is alive, here and below
        let callable = unsafe { sys::nautilus_executable_find(self.0.raw, string_ref(name)) };
        if callable.is_null() {
            return Err(last_error());
        }
        Ok(Function {
            executable: self.0.clone(),
            callable,
            signature: PhantomData,
        })
    }

    /// The names of the exported functions, sorted.
    pub fn function_names(&self) -> Vec<String> {
        unsafe {
            let count = sys::nautilus_executable_function_count(self.0.raw);
            let callables = (0..count).map(|i| sys::nautilus_executable_function(self.0.raw, i));
            callables
                .map(|callable| text(sys::nautilus_callable_name(callable)))
                .collect()
        }
    }

    /// 0 while the code of the first of two tiers runs, otherwise 1.
    pub fn tier(&self) -> i32 {
        unsafe { sys::nautilus_executable_tier(self.0.raw) }
    }
    /// How far the second tier is.
    pub fn promotion(&self) -> Promotion {
        let mut state = 0;
        let message = owned_text(|out| unsafe { sys::nautilus_executable_promotion(self.0.raw, &mut state, out) });
        let message = message.unwrap_or_else(|error| error.to_string());
        match state as u32 {
            sys::NAUTILUS_PROMOTION_NONE => Promotion::None,
            sys::NAUTILUS_PROMOTION_QUEUED => Promotion::Queued,
            sys::NAUTILUS_PROMOTION_RUNNING => Promotion::Running,
            sys::NAUTILUS_PROMOTION_DONE => Promotion::Done,
            sys::NAUTILUS_PROMOTION_CANCELLED => Promotion::Failed("cancelled".to_owned()),
            sys::NAUTILUS_PROMOTION_SKIPPED => Promotion::Failed("not admitted".to_owned()),
            _ => Promotion::Failed(message),
        }
    }
    /// Asks for the second tier now instead of after many calls. Returns whether that was news.
    pub fn promote(&self) -> bool {
        unsafe { sys::nautilus_executable_promote(self.0.raw) }
    }
    /// Waits until no promotion is queued or running, for at most `timeout` if there is one. Returns `false` if the time
    /// was over first.
    pub fn wait_for_promotion(&self, timeout: Option<Duration>) -> bool {
        unsafe { sys::nautilus_executable_wait_for_promotion(self.0.raw, milliseconds(timeout)) }
    }
    /// What the engine knows about the code: tiers, backends, functions, and whether an image of it would be portable.
    pub fn explain(&self) -> Result<String> {
        owned_text(|out| unsafe { sys::nautilus_executable_explain(self.0.raw, out) })
    }

    /// Compiles the module into an object for the linker and a C header, for a program that needs neither Rust nor this
    /// library. The library has to contain the `mlir` backend. A function that is called with
    /// [`invoke`](crate::invoke) has no name that a linker knows, so a module that calls one is an
    /// [`Error::Unavailable`].
    pub fn emit_object(&self, options: &AotOptions) -> Result<Object> {
        // SAFETY: the executable is alive
        unsafe { Object::emit(self.0.raw, options) }
    }

    /// Saves the module, so that [`Engine::load`](crate::Engine::load) needs neither the Rust code that built it nor the
    /// work of building it. Other processes can load it if every native function it calls has a name in the symbols of the
    /// engine, or in `symbols`.
    pub fn save(&self, symbols: Option<&Symbols>) -> Result<Image> {
        let table = symbols.map(Symbols::share);
        let mut bytes = sys::NautilusBytes {
            data: std::ptr::null_mut(),
            length: 0,
        };
        let status = match &table {
            Some(table) => unsafe {
                sys::nautilus_executable_save(self.0.raw, Some(namer), table.address(), &mut bytes)
            },
            None => unsafe { sys::nautilus_executable_save(self.0.raw, None, std::ptr::null_mut(), &mut bytes) },
        };
        crate::error::check(status)?;
        // SAFETY: the call succeeded, so that the bytes are ours
        unsafe {
            let copy = std::slice::from_raw_parts(bytes.data, bytes.length).to_vec();
            sys::nautilus_bytes_dispose(bytes);
            Ok(Image::from_bytes(copy))
        }
    }
}

/// A timeout as the library takes it: negative for none.
pub(crate) fn milliseconds(timeout: Option<Duration>) -> i64 {
    timeout.map_or(-1, |timeout| {
        i64::try_from(timeout.as_millis()).unwrap_or(i64::MAX / 2_000_000)
    })
}
