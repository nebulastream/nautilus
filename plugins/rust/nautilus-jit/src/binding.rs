//! Memory that a compile or a load gives to a module.
use crate::context::{current, reject, value};
use crate::error::string_ref;
use crate::sys;
use crate::val::Val;
use std::marker::PhantomData;

/// A named `T` that a module refers to and that every compile of it provides with [`Options::bind`], so that the module
/// can be compiled, or saved and loaded, for other data.
///
/// ```no_run
/// # use nautilus_jit::prelude::*;
/// # use std::sync::Arc;
/// # fn main() -> nautilus_jit::Result<()> {
/// let limit = Binding::<i64>::new("limit");
/// let mut module = Module::new();
/// // SAFETY: nobody writes to the value
/// let f = module.function("below", |x: Val<i64>| x.lt(unsafe { limit.as_ptr().load() }))?;
///
/// let mut options = Options::new();
/// options.bind(&limit, Arc::new(100));
/// let executable = Engine::new()?.compile_with(&module, &options)?;
/// assert!(executable.function(&f).call(99)?);
/// # Ok(())
/// # }
/// ```
///
/// [`Options::bind`]: crate::Options::bind
#[derive(Debug)]
pub struct Binding<T> {
    name: String,
    value: PhantomData<fn() -> T>,
}
impl<T> Clone for Binding<T> {
    fn clone(&self) -> Self {
        Binding {
            name: self.name.clone(),
            value: PhantomData,
        }
    }
}
impl<T: 'static> Binding<T> {
    pub(crate) const LAYOUT: (u32, u32) = {
        assert!(size_of::<T>() <= u32::MAX as usize, "a binding is smaller than 4 GiB");
        (size_of::<T>() as u32, align_of::<T>() as u32)
    };

    /// A binding. Those with the same name in a module are the same one, and have the same type.
    pub fn new(name: impl Into<String>) -> Self {
        Binding {
            name: name.into(),
            value: PhantomData,
        }
    }
    /// Its name.
    pub fn name(&self) -> &str {
        &self.name
    }
    /// The address of the value, in the code of a function.
    #[track_caller]
    pub fn as_ptr(&self) -> Val<*const T> {
        self.build()
    }
    /// The address of the value for writing. It must have been given with
    /// [`Options::bind_ptr`](crate::Options::bind_ptr).
    #[track_caller]
    pub fn as_mut_ptr(&self) -> Val<*mut T> {
        self.build()
    }

    #[track_caller]
    fn build<P: 'static>(&self) -> Val<P> {
        let (size, align) = Self::LAYOUT;
        if size == 0 {
            reject("a binding of a type without size");
        }
        // SAFETY: the function is being built
        Val::from_raw(value(unsafe {
            sys::nautilus_build_binding(current(), string_ref(&self.name), size.max(1), align)
        }))
    }
}
