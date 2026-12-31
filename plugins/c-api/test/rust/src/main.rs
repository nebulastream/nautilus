//! A smoke test of bindings that bindgen makes from the headers of the C API: a function that calls back into Rust, its
//! errors, an SSA-level function, and an image of the module, through libnautilus-c.
#![allow(
    non_upper_case_globals,
    non_camel_case_types,
    non_snake_case,
    dead_code
)]

mod nautilus {
    include!(concat!(env!("OUT_DIR"), "/nautilus.rs"));
}
use nautilus::*;
use std::{ffi::c_void, ptr::null_mut, slice, str};

const I64: NautilusType = NAUTILUS_TYPE_I64 as NautilusType;
const OK: NautilusStatus = NAUTILUS_OK as NautilusStatus;

fn string(text: &str) -> NautilusStringRef {
    NautilusStringRef {
        data: text.as_ptr().cast(),
        length: text.len(),
    }
}
fn text<'a>(string: NautilusStringRef) -> &'a str {
    unsafe { str::from_utf8(slice::from_raw_parts(string.data.cast(), string.length)).unwrap() }
}
fn last_error<'a>() -> &'a str {
    text(unsafe { nautilus_last_error_message() })
}
fn i64_scalar(value: i64) -> NautilusScalar {
    let mut scalar: NautilusScalar = unsafe { std::mem::zeroed() };
    scalar.type_ = I64;
    scalar.as_.i64_ = value;
    scalar
}

/// Called by the compiled code. It must not unwind, so it reports an error with `nautilus_raise`.
extern "C" fn root(x: i64) -> i64 {
    if x < 0 {
        unsafe { nautilus_raise(string("the root of a negative number")) };
        return 0;
    }
    (x as f64).sqrt() as i64
}
extern "C" fn resolve(_user: *mut c_void, name: NautilusStringRef) -> *mut c_void {
    if text(name) == "root" {
        root as *mut c_void
    } else {
        null_mut()
    }
}

unsafe fn call(
    executable: NautilusExecutableRef,
    name: &str,
    argument: i64,
) -> Result<i64, String> {
    let arguments = [i64_scalar(argument)];
    let mut result = i64_scalar(0);
    match nautilus_executable_call(executable, string(name), arguments.as_ptr(), 1, &mut result) {
        OK => Ok(result.as_.i64_),
        _ => Err(last_error().to_string()),
    }
}

unsafe fn check(executable: NautilusExecutableRef) {
    assert!(!executable.is_null(), "{}", last_error());
    assert_eq!(call(executable, "f", 144), Ok(13));
    assert!(call(executable, "f", -1)
        .unwrap_err()
        .contains("the root of a negative number"));
    nautilus_executable_dispose(executable);
}

/// `f(x) = root(x) + 1`, compiled, saved and loaded.
unsafe fn structured(engine: NautilusEngineRef) {
    let module = nautilus_module_create();
    let f = nautilus_module_add_function(
        module,
        string("f"),
        I64,
        &I64,
        1,
        NAUTILUS_LINKAGE_EXPORTED as NautilusLinkage,
    );
    let x = nautilus_build_param(f, 0);
    let value = nautilus_build_call_symbol(f, string("root"), I64, &x, 1);
    nautilus_build_check_raised(f);
    let one = nautilus_build_int(f, I64, 1);
    nautilus_build_return(
        f,
        nautilus_build_binary(f, NAUTILUS_OP_ADD as NautilusBinaryOp, value, one),
    );
    assert_eq!(nautilus_function_finish(f), OK, "{}", last_error());
    let executable = nautilus_engine_compile(engine, module, null_mut());
    nautilus_module_dispose(module);
    assert!(!executable.is_null(), "{}", last_error());

    let mut image: NautilusBytes = std::mem::zeroed();
    assert_eq!(
        nautilus_executable_save(executable, None, null_mut(), &mut image),
        OK,
        "{}",
        last_error()
    );
    check(executable);
    check(nautilus_engine_load(
        engine,
        image.data.cast(),
        image.length,
        null_mut(),
    ));
    nautilus_bytes_dispose(image);
}

/// `twice(x) = x + x` at the SSA level.
unsafe fn ssa(engine: NautilusEngineRef) {
    let module = nautilus_ir_module_create();
    let b = nautilus_ir_add_function(
        module,
        string("twice"),
        I64,
        &I64,
        1,
        NAUTILUS_LINKAGE_EXPORTED as NautilusLinkage,
        0,
    );
    let x = nautilus_ir_block_param(b, nautilus_ir_entry_block(b), 0);
    let sum = nautilus_ir_build_op(b, NAUTILUS_IR_OP_ADD as NautilusIrOp, 0, [x, x].as_ptr(), 2);
    nautilus_ir_build_ret(b, sum);
    assert_eq!(nautilus_ir_module_finish(module), OK, "{}", last_error());
    let executable = nautilus_ir_compile(engine, module, null_mut());
    assert!(!executable.is_null(), "{}", last_error());
    assert_eq!(call(executable, "twice", 21), Ok(42));
    nautilus_executable_dispose(executable);
    assert_eq!(
        nautilus_ir_value_type(module, sum),
        NAUTILUS_TYPE_VOID as NautilusType
    );
    assert_eq!(
        nautilus_last_error_code(),
        NAUTILUS_ERROR_STALE_HANDLE as NautilusStatus
    );
    nautilus_ir_module_dispose(module);
}

fn main() {
    unsafe {
        assert_eq!(nautilus_c_api_version(), NAUTILUS_C_API_VERSION);
        let engine = nautilus_engine_create(null_mut());
        assert_eq!(
            nautilus_engine_set_resolver(engine, Some(resolve), null_mut()),
            OK
        );
        structured(engine);
        ssa(engine);
        nautilus_engine_dispose(engine);
    }
}
