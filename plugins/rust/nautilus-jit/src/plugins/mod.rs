//! The plugins of Nautilus, each behind the feature of its name.
use crate::context::{current, reject, value};
use crate::error::string_ref;
use crate::sys;

#[cfg(feature = "aot")]
pub mod aot;
#[cfg(feature = "builtin")]
pub mod builtin;
#[cfg(feature = "cache")]
pub mod cache;
#[cfg(any(feature = "simd", feature = "builtin"))]
mod extension;
#[cfg(feature = "gpu")]
pub mod gpu;
#[cfg(feature = "profiling")]
pub mod profiling;
#[cfg(feature = "simd")]
pub mod simd;
#[cfg(feature = "specialization")]
pub mod specialization;
#[cfg(feature = "specialization")]
mod speculation;
#[cfg(feature = "std")]
mod std_methods;

/// Whether the library that is loaded has the function `name` of a plugin, such as `"std.sqrt_f64"`.
pub fn has_intrinsic(name: &str) -> bool {
    // SAFETY: the name is valid during the call
    unsafe { sys::nautilus_has_intrinsic(string_ref(name)) }
}

/// Calls a function that a plugin registered. The methods of this crate are made of it; it is for plugins that the crate
/// does not know.
///
/// # Safety
/// The function returns an `R`, and it is given what it needs.
#[track_caller]
pub unsafe fn intrinsic<R: crate::HostReturn, Args>(name: &str, arguments: impl crate::StagedArgs<Args>) -> R::Staged {
    R::staged(raw_intrinsic(name, arguments.values().as_slice()))
}

#[track_caller]
fn missing(name: &str) {
    let plugin = name.split('.').next().unwrap_or_default();
    reject(format!(
        "libnautilus-c has no `{name}`: it needs the plugin `{plugin}` (-DNAUTILUS_C_API_PLUGINS=all)"
    ));
}

/// The types of the arguments are checked by the library.
#[track_caller]
pub(crate) fn raw_intrinsic(name: &str, arguments: &[sys::NautilusValue]) -> sys::NautilusValue {
    if !has_intrinsic(name) {
        missing(name);
        return sys::NautilusValue { id: 0, function: 0 };
    }
    // SAFETY: the function is being built
    value(unsafe {
        sys::nautilus_build_call_intrinsic(current(), string_ref(name), arguments.as_ptr(), arguments.len())
    })
}
#[cfg(any(feature = "std", feature = "gpu"))]
#[track_caller]
pub(crate) fn scalar_intrinsic<T: crate::Scalar>(name: &str, arguments: &[sys::NautilusValue]) -> crate::Val<T> {
    crate::Val::from_raw(raw_intrinsic(name, arguments))
}
