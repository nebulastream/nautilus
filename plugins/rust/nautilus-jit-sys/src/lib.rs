//! The [C API of Nautilus](https://github.com/nebulastream/nautilus/blob/main/docs/c-api.md), as it is. The crate
//! `nautilus-jit` has the safe and idiomatic API.
#![allow(non_upper_case_globals, non_camel_case_types, non_snake_case, missing_docs)]
#![allow(unknown_lints, clippy::all, unsafe_op_in_unsafe_fn, unnecessary_transmutes)]

include!("bindings.rs");

/// The version of the C API that the bindings were generated from, as [`nautilus_c_api_version`] returns it.
pub const API_VERSION: u32 = NAUTILUS_C_API_VERSION_MAJOR << 16 | NAUTILUS_C_API_VERSION_MINOR;
