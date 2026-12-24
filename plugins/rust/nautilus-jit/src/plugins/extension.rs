//! The types and operations that plugins add to the core. Their values are values of the compiled code like the numbers,
//! but only the operations of the plugin compute with them.
use super::missing;
use crate::context::{current, status, value};
use crate::error::string_ref;
use crate::sys;

/// The type `name`.
#[track_caller]
pub(crate) fn extension_type(name: &str) -> sys::NautilusType {
    // SAFETY: the name is valid during the call
    let found = unsafe { sys::nautilus_ir_extension_type(string_ref(name)) };
    if found == sys::NAUTILUS_TYPE_VOID as sys::NautilusType {
        missing(name);
    }
    found
}

/// The operation `name` with a result of a type, or of none. The library checks the types.
#[track_caller]
pub(crate) fn operation(name: &str, result: sys::NautilusType, operands: &[sys::NautilusValue]) -> sys::NautilusValue {
    // SAFETY: the name is valid during the call
    if !unsafe { sys::nautilus_has_extension(string_ref(name)) } {
        missing(name);
        return sys::NautilusValue { id: 0, function: 0 };
    }
    // SAFETY: the function is being built, here and below
    value(unsafe {
        sys::nautilus_build_extension(current(), string_ref(name), result, operands.as_ptr(), operands.len())
    })
}

/// A constant, whose size is that of the type.
#[track_caller]
pub(crate) fn constant(of: sys::NautilusType, bytes: &[u8]) -> sys::NautilusValue {
    value(unsafe { sys::nautilus_build_bytes(current(), of, bytes.as_ptr().cast(), bytes.len()) })
}

/// A variable that starts with a value. Of a variable, it is a copy of the value that it has now.
#[track_caller]
pub(crate) fn variable(initial: sys::NautilusValue) -> sys::NautilusValue {
    value(unsafe { sys::nautilus_build_variable(current(), initial) })
}
#[track_caller]
pub(crate) fn assign(variable: sys::NautilusValue, new: sys::NautilusValue) {
    status(unsafe { sys::nautilus_build_assign(current(), variable, new) });
}
