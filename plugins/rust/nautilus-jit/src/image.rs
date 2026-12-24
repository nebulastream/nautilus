//! Saved modules.
use crate::error::{last_error, owned_text, text, Result};
use crate::sys;

/// A compiled module in a form that does not depend on the backend, made by [`Executable::save`](crate::Executable::save).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Image(Vec<u8>);
impl Image {
    /// An image that was read from somewhere. Nothing is checked before it is used.
    pub fn from_bytes(bytes: impl Into<Vec<u8>>) -> Self {
        Image(bytes.into())
    }
    /// The bytes, to be written somewhere.
    pub fn as_bytes(&self) -> &[u8] {
        &self.0
    }
    /// What the image says about itself. It need not be loadable in this process.
    pub fn info(&self) -> Result<ImageInfo> {
        // SAFETY: the bytes are valid during the call, and so is the result below
        let info = unsafe { sys::nautilus_image_inspect(self.0.as_ptr().cast(), self.0.len()) };
        if info.is_null() {
            return Err(last_error());
        }
        struct Dispose(sys::NautilusImageInfoRef);
        impl Drop for Dispose {
            fn drop(&mut self) {
                // SAFETY: it is ours
                unsafe { sys::nautilus_image_info_dispose(self.0) };
            }
        }
        let info = Dispose(info);
        let raw = info.0;
        // SAFETY: the indices are smaller than the counts
        unsafe {
            let functions = (0..sys::nautilus_image_info_function_count(raw))
                .map(|i| text(sys::nautilus_image_info_function_name(raw, i)));
            let bindings = (0..sys::nautilus_image_info_binding_count(raw)).map(|i| {
                let (mut size, mut align) = (0, 0);
                let name = text(sys::nautilus_image_info_binding(raw, i, &mut size, &mut align));
                BindingInfo {
                    name,
                    size: size as usize,
                    align: align as usize,
                }
            });
            Ok(ImageInfo {
                portable: sys::nautilus_image_info_is_portable(raw),
                module: text(sys::nautilus_image_info_module_name(raw)),
                functions: functions.collect(),
                bindings: bindings.collect(),
                text: owned_text(|out| sys::nautilus_image_info_print(raw, out))?,
            })
        }
    }
}
impl AsRef<[u8]> for Image {
    fn as_ref(&self) -> &[u8] {
        &self.0
    }
}

/// What an [`Image`] says about itself.
#[derive(Clone, Debug)]
#[non_exhaustive]
pub struct ImageInfo {
    /// Whether other processes can load it.
    pub portable: bool,
    /// The name of the module, empty if it has none.
    pub module: String,
    /// The exported functions.
    pub functions: Vec<String>,
    /// The bindings that a load must provide.
    pub bindings: Vec<BindingInfo>,
    /// All of it as text.
    pub text: String,
}

/// A [`Binding`](crate::Binding) of an [`Image`].
#[derive(Clone, Debug, PartialEq, Eq)]
#[non_exhaustive]
pub struct BindingInfo {
    /// The name.
    pub name: String,
    /// The size of the type in bytes.
    pub size: usize,
    /// The alignment of the type in bytes.
    pub align: usize,
}
