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
///
/// Code that `invoke` made refers to a function by its name and its signature, as in `price: fn(i64) -> i64`: symbols that
/// have another signature for the name do not have the function.
#[derive(Clone, Debug)]
#[must_use]
pub struct Symbols {
    addresses: HashMap<String, usize>,
    names: HashMap<usize, String>,
}

/// Between the name of a function and its signature. A signature does not contain it, so what is behind the last one is
/// the signature, whatever the name.
const TYPED: &str = ": ";
/// What the names of the functions of this crate start with.
const OWN: &str = "nautilus-jit.";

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
        // If the compiler merged two functions after all, nobody knows which one is meant: then the address has no name
        // and the image is not portable. That is what an empty one says.
        let signature = |name: &str| name.rsplit_once(TYPED).map(|(_, signature)| signature.to_owned());
        let known = self.names.entry(address).or_insert_with(|| name.to_owned());
        if known.is_empty() || signature(known) != signature(name) {
            known.clear();
        } else {
            name.clone_into(known);
        }
        self
    }

    /// Safe code gives a name to any function, also one that other symbols have for a function that takes something else,
    /// and compiled code calls what it finds without a check. So it looks for the name with the signature.
    fn add_typed(mut self, name: &str, signature: &str, address: *const ()) -> Self {
        // for `symbol`, whose caller promises the signature; not if the name could be one that safe code looks for
        if !name.contains(TYPED) && !name.starts_with(OWN) {
            self.addresses.insert(name.to_owned(), address.expose_provenance());
        }
        self.add(&format!("{name}{TYPED}{signature}"), address)
    }

    /// Names a function that [`invoke`](crate::invoke) calls. The name must be the same in every process.
    pub fn function<Args, F: NativeFn<Args>>(self, name: &str, function: F) -> Self
    where
        <F::Output as NativeReturn>::Value: HostReturn,
    {
        let _ = function;
        self.add_typed(name, &F::signature(), F::raising_shim())
    }
    /// Names a function that [`invoke_no_throw`](crate::invoke_no_throw) calls.
    pub fn function_no_throw<Args, F: NativeFn<Args>>(self, name: &str, function: F) -> Self
    where
        F::Output: HostReturn,
    {
        let _ = function;
        self.add_typed(name, &format!("no_throw {}", F::signature()), F::plain_shim())
    }

    /// Names the address of a native function or of memory.
    ///
    /// # Safety
    /// Code that refers to the name finds there what it expects, for as long as it runs. So does code that refers to the
    /// address and that is compiled or loaded with other symbols: what they have for the name.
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
