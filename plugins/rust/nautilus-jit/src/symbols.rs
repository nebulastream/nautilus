//! Names of native functions, which make an image portable.
use crate::error::text;
use crate::invoke::{NativeFn, NativeReturn};
use crate::sys;
use crate::types::HostReturn;
use std::any::Any;
use std::collections::HashMap;
use std::ffi::c_void;
use std::sync::Arc;

/// Names for the native functions that modules call. An address is a different one in every process: a saved module finds
/// the functions again by these names. An engine takes them with [`EngineBuilder::symbols`](crate::EngineBuilder::symbols).
///
/// ```no_run
/// # use nautilus_jit::prelude::*;
/// # fn price(key: i64) -> i64 { key }
/// # fn main() -> nautilus_jit::Result<()> {
/// let symbols = Symbols::new().function("price", price); // for `invoke(price, …)`
/// let engine = Engine::builder().symbols(symbols).build()?;
/// # Ok(())
/// # }
/// ```
#[derive(Clone, Debug)]
#[must_use]
pub struct Symbols {
    addresses: HashMap<String, usize>,
    names: HashMap<usize, String>,
}
impl Symbols {
    /// The functions that this crate itself has compiled code call.
    pub fn new() -> Self {
        let symbols = Symbols {
            addresses: HashMap::new(),
            names: HashMap::new(),
        };
        symbols.add("nautilus-jit.out_of_bounds", crate::slice::out_of_bounds_address())
    }

    fn add(mut self, name: &str, address: *const ()) -> Self {
        let address = address.expose_provenance();
        self.addresses.insert(name.to_owned(), address);
        self.names.insert(address, name.to_owned());
        self
    }

    /// Names a function that [`invoke`](crate::invoke) calls. The name must be the same in every process.
    pub fn function<Args, F: NativeFn<Args>>(self, name: &str, function: F) -> Self
    where
        <F::Output as NativeReturn>::Value: HostReturn,
    {
        let _ = function;
        self.add(name, F::raising_shim())
    }
    /// Names a function that [`invoke_no_throw`](crate::invoke_no_throw) calls.
    pub fn function_no_throw<Args, F: NativeFn<Args>>(self, name: &str, function: F) -> Self
    where
        F::Output: HostReturn,
    {
        let _ = function;
        self.add(name, F::plain_shim())
    }

    /// Names the address of a native function or of memory.
    ///
    /// # Safety
    /// Code that refers to the name finds there what it expects, for as long as it runs.
    pub unsafe fn address(self, name: &str, address: *const ()) -> Self {
        self.add(name, address)
    }

    pub(crate) fn share(&self) -> Table {
        Table(Arc::new(self.clone()))
    }
}
impl Default for Symbols {
    fn default() -> Self {
        Symbols::new()
    }
}

/// The symbols as the callbacks of the C API take them.
pub(crate) struct Table(Arc<Symbols>);
impl Table {
    pub(crate) fn address(&self) -> *mut c_void {
        Arc::as_ptr(&self.0).cast_mut().cast()
    }
    pub(crate) fn into_any(self) -> Arc<dyn Any + Send + Sync> {
        self.0
    }
    /// The address with the ownership of the table, which [`release`] takes back.
    pub(crate) fn into_raw(self) -> *mut c_void {
        Arc::into_raw(self.0).cast_mut().cast()
    }
}

/// # Safety
/// `user` is of [`Table::into_raw`], and not used afterwards.
pub(crate) unsafe extern "C" fn release(user: *mut c_void) {
    // SAFETY: the caller promises it
    drop(unsafe { Arc::from_raw(user.cast_const().cast::<Symbols>()) });
}

/// # Safety
/// `user` is the address of a [`Table`] that is alive.
pub(crate) unsafe extern "C" fn namer(user: *mut c_void, address: *const c_void) -> sys::NautilusStringRef {
    // SAFETY: the caller promises it
    let symbols = unsafe { &*user.cast::<Symbols>() };
    symbols
        .names
        .get(&address.addr())
        .map_or(crate::error::string_ref(""), |name| crate::error::string_ref(name))
}

/// # Safety
/// `user` is the address of a [`Table`] that is alive, and `name` is valid during the call.
pub(crate) unsafe extern "C" fn resolver(user: *mut c_void, name: sys::NautilusStringRef) -> *mut c_void {
    // SAFETY: the caller promises it
    let (symbols, name) = unsafe { (&*user.cast::<Symbols>(), text(name)) };
    symbols.addresses.get(&name).map_or(std::ptr::null_mut(), |&address| {
        std::ptr::with_exposed_provenance_mut(address)
    })
}
