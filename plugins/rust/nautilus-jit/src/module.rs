//! Modules: functions that are compiled together.
use crate::context::{build, Shared, Within};
use crate::error::{check, last_error, owned_text, string_ref, Error, Result};
use crate::function::{FunctionRef, Signature, StagedFunction};
use crate::sys;
use std::any::TypeId;
use std::fmt;
use std::marker::PhantomData;
use std::sync::atomic::{AtomicU64, Ordering};
use std::sync::{Arc, Once};

/// A function as the executable has to know it.
#[derive(Clone)]
pub(crate) struct Declared {
    pub name: Arc<str>,
    pub signature: TypeId,
    pub signature_name: &'static str,
}

/// A set of functions that are compiled together and may call each other.
///
/// ```no_run
/// # use nautilus_jit::prelude::*;
/// # fn main() -> nautilus_jit::Result<()> {
/// let mut module = Module::new();
/// let square = module.function("square", |x: Val<i64>| x * x)?;
/// let distance = module.function("distance", |x: Val<i64>, y: Val<i64>| square.call(x) + square.call(y))?;
///
/// let executable = Engine::new()?.compile(&module)?;
/// assert_eq!(executable.function(&distance).call(3, 4)?, 25);
/// # Ok(())
/// # }
/// ```
pub struct Module {
    raw: sys::NautilusModuleRef,
    id: u64,
    functions: Vec<Declared>,
    /// What the code refers to by address, for the executables.
    keep: Vec<Shared>,
}
// SAFETY: a module is used by one thread at a time, not always the same one (nautilus/c/common.h)
unsafe impl Send for Module {}

impl fmt::Debug for Module {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        let functions = self
            .functions
            .iter()
            .map(|function| (&function.name, function.signature_name));
        f.write_str("Module ")?;
        f.debug_map().entries(functions).finish()
    }
}

/// The library that is loaded must have what the bindings were made for.
pub(crate) fn check_version() {
    static CHECKED: Once = Once::new();
    CHECKED.call_once(|| {
        // SAFETY: this function exists in every version
        let (found, wanted) = (unsafe { sys::nautilus_c_api_version() }, sys::API_VERSION);
        let version = |v: u32| format!("{}.{}", v >> 16, v & 0xffff);
        assert!(
            found >> 16 == wanted >> 16 && found >= wanted,
            "libnautilus-c has version {} of the C API, but this program needs {}",
            version(found),
            version(wanted)
        );
    });
}

impl Module {
    /// An empty module.
    pub fn new() -> Self {
        static IDS: AtomicU64 = AtomicU64::new(1);
        check_version();
        // SAFETY: it takes no arguments
        let raw = unsafe { sys::nautilus_module_create() };
        assert!(!raw.is_null(), "{}", last_error());
        Module {
            raw,
            id: IDS.fetch_add(1, Ordering::Relaxed),
            functions: Vec::new(),
            keep: Vec::new(),
        }
    }

    /// An empty module with a name, whose functions other modules can [`import`](crate::import).
    pub fn named(name: &str) -> Result<Self> {
        let module = Module::new();
        // SAFETY: the module is alive, here and below
        check(unsafe { sys::nautilus_module_set_name(module.raw, string_ref(name)) })?;
        Ok(module)
    }

    pub(crate) fn raw(&self) -> sys::NautilusModuleRef {
        self.raw
    }
    pub(crate) fn id(&self) -> u64 {
        self.id
    }
    pub(crate) fn functions(&self) -> &[Declared] {
        &self.functions
    }
    pub(crate) fn keep(&self) -> &[Shared] {
        &self.keep
    }
    /// Gives the module to C code, which disposes it.
    #[cfg(feature = "specialization")]
    pub(crate) fn into_parts(self) -> (sys::NautilusModuleRef, Vec<Declared>, Vec<Shared>) {
        let mut module = std::mem::ManuallyDrop::new(self);
        let functions = std::mem::take(&mut module.functions);
        let keep = std::mem::take(&mut module.keep);
        (module.raw, functions, keep)
    }

    /// Adds a function and builds it by running `body` once. The signature comes from the parameters of `body`.
    ///
    /// Fails with [`Error::Build`] if `body` does something that is not allowed. The module cannot be compiled then.
    pub fn function<Args, F: StagedFunction<Args>>(
        &mut self,
        name: &str,
        body: F,
    ) -> Result<FunctionRef<F::Signature>> {
        let function = self.declare(name)?;
        self.define(function, body)?;
        Ok(function)
    }

    /// [`function`](Self::function) for one that only the module itself calls. It can be inlined away.
    pub fn internal_function<Args, F: StagedFunction<Args>>(
        &mut self,
        name: &str,
        body: F,
    ) -> Result<FunctionRef<F::Signature>> {
        let function = self.add(name, sys::NAUTILUS_LINKAGE_INTERNAL)?;
        self.define(function, body)?;
        Ok(function)
    }

    /// Declares a function that is built later with [`define`](Self::define), so that others, and the function itself, can
    /// call it.
    ///
    /// ```no_run
    /// # use nautilus_jit::prelude::*;
    /// # fn main() -> nautilus_jit::Result<()> {
    /// let mut module = Module::new();
    /// let factorial = module.declare::<fn(u64) -> u64>("factorial")?;
    /// module.define(factorial, |n: Val<u64>| if_else(n.le(1), || Val::from(1), || n * factorial.call(n - 1)))?;
    /// # Ok(())
    /// # }
    /// ```
    pub fn declare<S: Signature>(&mut self, name: &str) -> Result<FunctionRef<S>> {
        self.add(name, sys::NAUTILUS_LINKAGE_EXPORTED)
    }

    fn add<S: Signature>(&mut self, name: &str, linkage: u32) -> Result<FunctionRef<S>> {
        let parameters = S::parameters();
        let raw = unsafe {
            sys::nautilus_module_add_function(
                self.raw,
                string_ref(name),
                <S::Return as crate::types::HostReturn>::RESULT,
                parameters.as_ptr(),
                parameters.len(),
                linkage as i32,
            )
        };
        if raw.is_null() {
            return Err(last_error());
        }
        let index = self.functions.len();
        self.functions.push(Declared {
            name: name.into(),
            signature: TypeId::of::<S>(),
            signature_name: std::any::type_name::<S>(),
        });
        Ok(FunctionRef {
            raw,
            module: self.id,
            index,
            signature: PhantomData,
        })
    }

    /// Builds a function that was [declared](Self::declare).
    pub fn define<Args, F: StagedFunction<Args>>(
        &mut self,
        function: FunctionRef<F::Signature>,
        body: F,
    ) -> Result<()> {
        if function.module != self.id {
            return Err(Error::Invalid("the function belongs to another module".to_owned()));
        }
        let failed = |message, at| {
            let function = self.functions[function.index].name.to_string();
            Error::Build { function, message, at }
        };
        let within = Within {
            id: self.id,
            raw: self.raw,
        };
        // SAFETY: the type of the reference is the signature that the function was added with
        let built = build(function.raw, within, || unsafe { body.build() });
        let at = built.failed_at;
        if let Some(message) = built.error {
            // it stays unfinished: the module cannot be compiled
            return Err(failed(message, at));
        }
        check(unsafe { sys::nautilus_function_finish(function.raw) }).map_err(|error| match error {
            Error::Build { .. } | Error::Internal(_) => error,
            other => failed(other.to_string(), at),
        })?;
        self.keep.extend(built.keep);
        Ok(())
    }

    /// The module as text, in the intermediate representation of Nautilus, for debugging. No function can be added
    /// afterwards.
    pub fn to_ir_text(&self) -> Result<String> {
        owned_text(|out| unsafe { sys::nautilus_module_print(self.raw, out) })
    }
}
impl Default for Module {
    fn default() -> Self {
        Module::new()
    }
}
impl Drop for Module {
    fn drop(&mut self) {
        unsafe { sys::nautilus_module_dispose(self.raw) };
    }
}
