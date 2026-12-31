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
    /// Whether the result is C++ for Clang (with `-fno-finite-loops`) or GCC instead of an object. The library has to
    /// contain the `cpp` backend then.
    pub cpp: bool,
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
    /// The relocatable object, or the text of the C++ file.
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
            output: if options.cpp {
                sys::NAUTILUS_AOT_OUTPUT_CPP as sys::NautilusAotOutput
            } else {
                sys::NAUTILUS_AOT_OUTPUT_OBJECT as sys::NautilusAotOutput
            },
        };
        let mut bytes = sys::NautilusBytes {
            data: std::ptr::null_mut(),
            length: 0,
        };
        // SAFETY: the executable is alive, and the text of the options outlives the call
        let header =
            owned_text(|out| unsafe { sys::nautilus_executable_emit_object(executable, &raw, &mut bytes, out) })?;
        // SAFETY: the call succeeded, so the bytes are its result, which is disposed of once
        let object = unsafe {
            let object = std::slice::from_raw_parts(bytes.data, bytes.length).to_vec();
            sys::nautilus_bytes_dispose(bytes);
            object
        };
        Ok(Object { object, header })
    }
}
