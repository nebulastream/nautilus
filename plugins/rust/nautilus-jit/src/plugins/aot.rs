//! The plugin `aot`: objects for the linker of a program without Nautilus.
//!
//! ```no_run
//! # use nautilus_jit::aot::Options;
//! # use nautilus_jit::prelude::*;
//! # fn main() -> Result<(), Box<dyn std::error::Error>> {
//! let mut module = Module::named("kernels")?;
//! module.function("double", |x: Val<i64>| x * 2)?;
//! let emitted = Engine::new()?.compile(&module)?.emit_object(&Options::new())?;
//! std::fs::write("kernels.o", &emitted.object)?;
//! std::fs::write("kernels.h", &emitted.header)?; // int64_t kernels_double(int64_t p0);
//! # Ok(())
//! # }
//! ```
use crate::error::{owned_text, string_ref};
use crate::sys;
use crate::{Executable, Result};

/// How [`Executable::emit_object`] compiles.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
#[non_exhaustive]
pub struct Options {
    /// What the name of every function starts with; by default the name of the module and an underscore.
    pub prefix: Option<String>,
    /// `"host"` or the name of a CPU as LLVM knows it; by default the baseline of the architecture.
    pub cpu: Option<String>,
    /// Whether a [`Binding`](crate::Binding) is an object that the program defines. By default every function gets the
    /// addresses of the bindings from its caller, in a struct that the header declares.
    pub bindings_from_linker: bool,
}
impl Options {
    /// The defaults.
    pub fn new() -> Self {
        Self::default()
    }
}

/// A module that was compiled ahead of time.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Object {
    /// The relocatable object.
    pub object: Vec<u8>,
    /// The C header that declares its functions and says what to link it with.
    pub header: String,
}
impl Executable {
    /// Compiles the module into an object for the linker and a C header, for a program that needs neither Rust nor this
    /// library. The library has to contain the `mlir` backend. A function that is called with
    /// [`invoke`](crate::invoke) has no name that a linker knows, so a module that calls one is an
    /// [`Error::Unavailable`](crate::Error::Unavailable).
    pub fn emit_object(&self, options: &Options) -> Result<Object> {
        let none = sys::NautilusStringRef {
            data: std::ptr::null(),
            length: 0,
        };
        let raw = sys::NautilusAotOptions {
            prefix: options.prefix.as_deref().map_or(none, string_ref),
            cpu: options.cpu.as_deref().map_or(none, string_ref),
            bindings: if options.bindings_from_linker {
                sys::NAUTILUS_AOT_BINDINGS_SYMBOLS as sys::NautilusAotBindings
            } else {
                sys::NAUTILUS_AOT_BINDINGS_CONTEXT as sys::NautilusAotBindings
            },
        };
        let mut bytes = sys::NautilusBytes {
            data: std::ptr::null_mut(),
            length: 0,
        };
        // SAFETY: the executable is alive, and the options are valid during the call
        let header =
            owned_text(|out| unsafe { sys::nautilus_executable_emit_object(self.0.raw(), &raw, &mut bytes, out) })?;
        // SAFETY: the call succeeded, so that the bytes are valid until they are disposed of
        let object = unsafe { std::slice::from_raw_parts(bytes.data, bytes.length) }.to_vec();
        unsafe { sys::nautilus_bytes_dispose(bytes) };
        Ok(Object { object, header })
    }
}
