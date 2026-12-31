//! Objects for a linker.
use crate::error::{owned_text, string_ref};
use crate::sys;
use crate::Result;

/// How [`Executable::emit_object`](crate::Executable::emit_object) compiles.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
#[non_exhaustive]
pub struct AotOptions {
    /// What the name of every function starts with; by default the name of the module and an underscore.
    pub prefix: Option<String>,
    /// `"host"` or the name of a CPU as LLVM knows it; by default the baseline of the architecture.
    pub cpu: Option<String>,
    /// Whether a [`Binding`](crate::Binding) is an object that the program defines. By default every function gets the
    /// addresses of the bindings from its caller, in a struct that the header declares.
    pub bindings_from_linker: bool,
}
impl AotOptions {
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
impl Object {
    /// # Safety
    /// The executable is alive.
    pub(crate) unsafe fn emit(executable: sys::NautilusExecutableRef, options: &AotOptions) -> Result<Self> {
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
        let header = owned_text(|out| sys::nautilus_executable_emit_object(executable, &raw, &mut bytes, out))?;
        let object = std::slice::from_raw_parts(bytes.data, bytes.length).to_vec();
        sys::nautilus_bytes_dispose(bytes);
        Ok(Object { object, header })
    }
}
