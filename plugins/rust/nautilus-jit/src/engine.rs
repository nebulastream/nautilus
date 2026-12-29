//! Engines and their options.
use crate::binding::Binding;
use crate::context::Shared;
use crate::error::{check, last_error, string_ref, text, Result};
use crate::executable::{Executable, Loaded};
use crate::function::{Function, StagedFunction};
use crate::image::Image;
use crate::module::{check_version, Declared, Module};
use crate::symbols::{namer, release, resolver, Symbols};
use crate::sys;
use std::fmt;
use std::sync::Arc;

/// The value of an option: a `bool`, an `i32`, an `f64` or a string, as the option has it.
pub trait OptionValue {
    #[doc(hidden)]
    fn set(self, options: &mut Options, name: &str) -> sys::NautilusStatus;
}
macro_rules! option_value {
    ($($type:ty: $set:ident($self:ident => $value:expr);)*) => {$(
        impl OptionValue for $type {
            fn set($self, options: &mut Options, name: &str) -> sys::NautilusStatus {
                // SAFETY: the options are alive, and copy the strings
                unsafe { sys::$set(options.raw, string_ref(name), $value) }
            }
        }
    )*};
}
option_value! {
    bool: nautilus_options_set_bool(self => self);
    i32: nautilus_options_set_int(self => self);
    f64: nautilus_options_set_double(self => self);
    &str: nautilus_options_set_string(self => string_ref(self));
    &String: nautilus_options_set_string(self => string_ref(self));
    String: nautilus_options_set_string(self => string_ref(&self));
}

/// The options of a compile, and the memory of its [bindings](Binding). Those of an engine are the defaults for them.
///
/// The names of the options are in `docs/options.md`. An unknown one has no effect.
pub struct Options {
    raw: sys::NautilusOptionsRef,
    keep: Vec<Shared>,
}
// SAFETY: they are changed through `&mut` only
unsafe impl Send for Options {}
unsafe impl Sync for Options {}

impl fmt::Debug for Options {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("Options")
    }
}
impl Options {
    /// No options.
    pub fn new() -> Self {
        check_version();
        // SAFETY: it takes no arguments
        let raw = unsafe { sys::nautilus_options_create() };
        assert!(!raw.is_null(), "{}", last_error());
        Options { raw, keep: Vec::new() }
    }

    /// Sets an option, such as `("engine.backend", "asmjit")`.
    ///
    /// # Panics
    /// If the name is empty.
    pub fn set(&mut self, name: &str, value: impl OptionValue) -> &mut Self {
        if let Err(error) = check(value.set(self, name)) {
            panic!("cannot set the option `{name}`: {error}");
        }
        self
    }

    /// Gives a binding its value. The compiled code keeps it alive.
    pub fn bind<T: Sync + Send + 'static>(&mut self, binding: &Binding<T>, value: Arc<T>) -> &mut Self {
        // SAFETY: `keep` is handed on to the executables
        unsafe { self.bind_ptr(binding, Arc::as_ptr(&value).cast_mut()) };
        self.keep.push(value);
        self
    }

    /// Gives a binding its memory, for code that writes to it.
    ///
    /// # Safety
    /// The memory is that of a `T` for as long as code runs that was compiled or loaded with these options.
    ///
    /// # Panics
    /// If the address is not aligned.
    pub unsafe fn bind_ptr<T: 'static>(&mut self, binding: &Binding<T>, address: *mut T) -> &mut Self {
        let (size, align) = Binding::<T>::LAYOUT;
        // SAFETY: the options are alive, and the caller promises the rest
        let status = unsafe {
            sys::nautilus_options_set_binding(self.raw, string_ref(binding.name()), address.cast(), size, align)
        };
        if let Err(error) = check(status) {
            panic!("cannot bind `{}`: {error}", binding.name());
        }
        self
    }

    /// Looks names up in `symbols` instead of those of the engine.
    pub fn symbols(&mut self, symbols: &Symbols) -> &mut Self {
        // The library owns the table: a tier that is compiled in the background looks names up when the options and the
        // executable may be gone.
        let table = symbols.share().into_raw();
        // SAFETY: the options are alive, and `release` gives back what `into_raw` took
        let status =
            unsafe { sys::nautilus_options_set_owned_resolver(self.raw, Some(resolver), table, Some(release)) };
        if let Err(error) = check(status) {
            panic!("cannot set the symbols: {error}");
        }
        self
    }

    pub(crate) fn raw(&self) -> sys::NautilusOptionsRef {
        self.raw
    }
}
impl Default for Options {
    fn default() -> Self {
        Options::new()
    }
}
impl Drop for Options {
    fn drop(&mut self) {
        // SAFETY: they are ours
        unsafe { sys::nautilus_options_dispose(self.raw) };
    }
}

/// Makes an [`Engine`] with options.
#[derive(Debug)]
#[must_use = "`build` makes the engine"]
pub struct EngineBuilder {
    options: Options,
    symbols: Option<Symbols>,
    /// What makes the engine: that of a plugin has a compiler of its own.
    pub(crate) create: unsafe extern "C" fn(sys::NautilusOptionsRef) -> sys::NautilusEngineRef,
}
impl Default for EngineBuilder {
    fn default() -> Self {
        EngineBuilder {
            options: Options::default(),
            symbols: None,
            create: sys::nautilus_engine_create,
        }
    }
}
impl EngineBuilder {
    /// Sets an option of `docs/options.md`.
    pub fn option(mut self, name: &str, value: impl OptionValue) -> Self {
        self.options.set(name, value);
        self
    }
    /// Pins the backend: `"asmjit"`, `"tbc"`, `"cpp"` or `"mlir"`. Without it the engine compiles with a fast one, and
    /// again with an optimizing one for a function that runs often.
    pub fn backend(self, name: &str) -> Self {
        self.option("engine.backend", name)
    }
    /// The names of native functions, for images that other processes load, and for [`symbol`](crate::symbol).
    pub fn symbols(mut self, symbols: Symbols) -> Self {
        self.symbols = Some(symbols);
        self
    }
    /// Makes the engine. Fails with [`Error::Unavailable`](crate::Error::Unavailable) for a backend that the library does
    /// not have.
    pub fn build(self) -> Result<Engine> {
        // SAFETY: the options are alive
        let raw = unsafe { (self.create)(self.options.raw()) };
        if raw.is_null() {
            return Err(last_error());
        }
        let mut engine = OwnedEngine {
            raw,
            keep: self.options.keep.clone(),
        };
        if let Some(symbols) = &self.symbols {
            let table = symbols.share();
            // SAFETY: the table lives as long as the engine and its executables
            check(unsafe { sys::nautilus_engine_set_namer(raw, Some(namer), table.address()) })?;
            check(unsafe { sys::nautilus_engine_set_resolver(raw, Some(resolver), table.address()) })?;
            engine.keep.push(table.into_any());
        }
        Ok(Engine(Arc::new(engine)))
    }
}

pub(crate) struct OwnedEngine {
    raw: sys::NautilusEngineRef,
    keep: Vec<Shared>,
}
// SAFETY: an engine may be used from several threads at once (nautilus/c/engine.h)
unsafe impl Send for OwnedEngine {}
unsafe impl Sync for OwnedEngine {}
impl Drop for OwnedEngine {
    fn drop(&mut self) {
        // SAFETY: it is ours
        unsafe { sys::nautilus_engine_dispose(self.raw) };
    }
}

/// Compiles modules. It is cheap to clone, and can be used from several threads.
///
/// ```no_run
/// # use nautilus_jit::prelude::*;
/// # fn main() -> nautilus_jit::Result<()> {
/// let engine = Engine::builder().backend("asmjit").build()?;
/// let sum_to = engine.compile_fn(|n: Val<i64>| {
///     let sum = Var::new(0);
///     for_(0, n, |i| sum.set(sum + i));
///     sum.get()
/// })?;
/// assert_eq!(sum_to.call(10)?, 45);
/// # Ok(())
/// # }
/// ```
#[derive(Clone)]
pub struct Engine(Arc<OwnedEngine>);
impl fmt::Debug for Engine {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Engine({})", self.backend_name())
    }
}

impl Engine {
    /// An engine with the default options, over which those of the environment variable `NAUTILUS_OPTIONS` are layered.
    pub fn new() -> Result<Self> {
        Engine::builder().build()
    }
    /// An engine with other options.
    pub fn builder() -> EngineBuilder {
        EngineBuilder::default()
    }

    pub(crate) fn raw(&self) -> sys::NautilusEngineRef {
        self.0.raw
    }

    /// The backend, `"asmjit"`, or both of two tiers, `"tiered(asmjit,mlir)"`.
    pub fn backend_name(&self) -> String {
        // SAFETY: the engine is alive, here and below
        unsafe { text(sys::nautilus_engine_backend_name(self.raw())) }
    }

    /// Compiles a single function.
    pub fn compile_fn<Args, F: StagedFunction<Args>>(&self, body: F) -> Result<Function<F::Signature>> {
        let mut module = Module::new();
        let function = module.function("execute", body)?;
        Ok(self.compile(&module)?.function(&function))
    }

    /// Compiles a module.
    pub fn compile(&self, module: &Module) -> Result<Executable> {
        self.compile_module(module, None)
    }
    /// Compiles a module with `options` layered on those of the engine.
    pub fn compile_with(&self, module: &Module, options: &Options) -> Result<Executable> {
        self.compile_module(module, Some(options))
    }

    fn compile_module(&self, module: &Module, options: Option<&Options>) -> Result<Executable> {
        let overrides = options.map_or(std::ptr::null_mut(), Options::raw);
        let raw = unsafe { sys::nautilus_engine_compile(self.raw(), module.raw(), overrides) };
        self.executable(raw, options, module.id(), module.functions(), module.keep())
    }

    /// Compiles a saved module. [`Executable::find`] finds its functions.
    ///
    /// # Safety
    /// An image is not verified to be harmless: it comes from a source that is trusted like a library that is linked. Its
    /// functions are only looked up with the signatures they were built with; 64-bit integers are not told apart by their
    /// sign, and a slice not from a pointer and a number.
    pub unsafe fn load(&self, image: &Image, options: &Options) -> Result<Executable> {
        let bytes = image.as_bytes();
        let raw = unsafe { sys::nautilus_engine_load(self.raw(), bytes.as_ptr().cast(), bytes.len(), options.raw()) };
        self.executable(raw, Some(options), 0, &[], &[])
    }

    fn executable(
        &self,
        raw: sys::NautilusExecutableRef,
        options: Option<&Options>,
        module: u64,
        functions: &[Declared],
        memory: &[Shared],
    ) -> Result<Executable> {
        if raw.is_null() {
            return Err(last_error());
        }
        let mut keep = self.0.keep.clone();
        keep.extend_from_slice(memory);
        keep.extend(options.iter().flat_map(|options| options.keep.iter().cloned()));
        // SAFETY: the executable is ours
        Ok(Executable(Arc::new(unsafe {
            Loaded::new(raw, keep, module, functions.to_vec())
        })))
    }
}
