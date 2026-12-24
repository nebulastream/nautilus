//! What can go wrong.
use crate::sys;
use std::any::Any;
use std::cell::RefCell;
use std::error::Error as StdError;
use std::fmt;
use std::panic::Location;

/// The result of an operation of this crate.
pub type Result<T> = std::result::Result<T, Error>;

/// What went wrong.
#[derive(Debug)]
#[non_exhaustive]
pub enum Error {
    /// The body of a function did something that Nautilus rejects, such as using a value after the loop it was made in.
    Build {
        /// The function that was being built.
        function: String,
        /// What was wrong.
        message: String,
        /// The place in the body that was rejected first, if one was.
        at: Option<&'static Location<'static>>,
    },
    /// A conversion, a pass or the backend failed.
    Compile(String),
    /// Something that the module refers to is missing or does not match: a binding, a function of another module, or a
    /// name that the resolver does not know.
    Link(String),
    /// The compiled function threw.
    Exception(Exception),
    /// A [`DirectFunction`](crate::DirectFunction) was asked for a function that may throw.
    MayThrow(String),
    /// There is no function of this name.
    NotFound(String),
    /// The function has another signature.
    Signature {
        /// The function.
        function: String,
        /// The signature it was asked for with.
        expected: String,
        /// The signature it has.
        found: String,
    },
    /// The bytes are not an image that this library can load, or are one that only the process that saved it can load.
    InvalidImage(String),
    /// The library does not have the backend, plugin or device.
    Unavailable(String),
    /// An argument that no other variant describes was rejected.
    Invalid(String),
    /// A bug in Nautilus.
    Internal(String),
}

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Error::Build { function, message, at } => {
                write!(f, "cannot build `{function}`: {message}")?;
                at.map_or(Ok(()), |at| {
                    write!(f, " (at {}:{}:{})", at.file(), at.line(), at.column())
                })
            }
            Error::Compile(message) => write!(f, "cannot compile: {message}"),
            Error::Link(message) => write!(f, "cannot link: {message}"),
            Error::Exception(exception) => exception.fmt(f),
            Error::MayThrow(message) => write!(f, "no direct call: {message}"),
            Error::Signature {
                function,
                expected,
                found,
            } => {
                write!(f, "`{function}` has the signature {found}, not {expected}")
            }
            Error::NotFound(message) | Error::Unavailable(message) | Error::Invalid(message) => f.write_str(message),
            Error::InvalidImage(message) => write!(f, "invalid image: {message}"),
            Error::Internal(message) => write!(f, "internal error: {message}"),
        }
    }
}

impl StdError for Error {
    fn source(&self) -> Option<&(dyn StdError + 'static)> {
        match self {
            Error::Exception(exception) => exception.source(),
            _ => None,
        }
    }
}

/// What a compiled function threw: a division by zero, an index out of bounds, or the error or panic of a Rust function
/// that it called with [`invoke`](crate::invoke).
#[derive(Debug)]
pub struct Exception {
    message: String,
    cause: Option<Raised>,
}

#[derive(Debug)]
pub(crate) enum Raised {
    Error(Box<dyn StdError + Send + Sync>),
    Panic(Payload),
}

/// The payload of a panic.
pub(crate) struct Payload(pub(crate) Box<dyn Any + Send>);
// SAFETY: a shared reference gives access to nothing
unsafe impl Sync for Payload {}
impl fmt::Debug for Payload {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str("(payload)")
    }
}
/// An application passes errors on to other threads.
const _: () = {
    const fn is_send_and_sync<T: Send + Sync>() {}
    is_send_and_sync::<Error>();
};

impl Exception {
    /// The error that the Rust function returned, if it is an `E`.
    pub fn downcast_ref<E: StdError + 'static>(&self) -> Option<&E> {
        match &self.cause {
            Some(Raised::Error(error)) => error.downcast_ref(),
            _ => None,
        }
    }

    /// Whether the Rust function panicked.
    pub fn is_panic(&self) -> bool {
        matches!(self.cause, Some(Raised::Panic(_)))
    }

    /// The payload of the panic, for [`std::panic::resume_unwind`].
    pub fn into_panic(self) -> Option<Box<dyn Any + Send>> {
        match self.cause {
            Some(Raised::Panic(payload)) => Some(payload.0),
            _ => None,
        }
    }
}

impl fmt::Display for Exception {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.message)
    }
}

impl StdError for Exception {
    fn source(&self) -> Option<&(dyn StdError + 'static)> {
        match &self.cause {
            Some(Raised::Error(error)) => Some(&**error),
            _ => None,
        }
    }
}

// with its message, which tells whether the error that a call reports is this one
thread_local!(static RAISED: RefCell<Option<(String, Raised)>> = const { RefCell::new(None) });

/// Reports an error from a native function that compiled code called. The next check in the compiled code, or the end of
/// the call, takes it.
pub(crate) fn raise(cause: Raised) {
    let message = match &cause {
        Raised::Error(error) => error.to_string(),
        Raised::Panic(payload) => {
            let text = payload.0.downcast_ref::<&str>().copied();
            let text = text.or_else(|| payload.0.downcast_ref::<String>().map(String::as_str));
            format!("panicked: {}", text.unwrap_or("(no message)"))
        }
    };
    // SAFETY: the message is copied
    unsafe { sys::nautilus_raise(string_ref(&message)) };
    // what was there is dropped after the borrow, because that runs code of the application
    let _old = RAISED.with(|raised| raised.replace(Some((message, cause))));
}

pub(crate) fn string_ref(text: &str) -> sys::NautilusStringRef {
    sys::NautilusStringRef {
        data: text.as_ptr().cast(),
        length: text.len(),
    }
}

/// # Safety
/// The string is valid during the call.
pub(crate) unsafe fn text(string: sys::NautilusStringRef) -> String {
    if string.length == 0 {
        return String::new();
    }
    // SAFETY: the caller promises it
    let bytes = unsafe { std::slice::from_raw_parts(string.data.cast::<u8>(), string.length) };
    String::from_utf8_lossy(bytes).into_owned()
}

/// The string that `write` hands over to its caller.
pub(crate) fn owned_text(write: impl FnOnce(*mut sys::NautilusString) -> sys::NautilusStatus) -> Result<String> {
    let mut string = sys::NautilusString {
        data: std::ptr::null_mut(),
        length: 0,
    };
    check(write(&mut string))?;
    // SAFETY: the call succeeded, so that the string is ours
    unsafe {
        let copy = text(sys::NautilusStringRef {
            data: string.data,
            length: string.length,
        });
        sys::nautilus_string_dispose(string);
        Ok(copy)
    }
}

/// The last error of this thread.
pub(crate) fn last_error() -> Error {
    // SAFETY: the message is valid until the next failing call
    let (code, message) = unsafe {
        (
            sys::nautilus_last_error_code() as u32,
            text(sys::nautilus_last_error_message()),
        )
    };
    match code {
        sys::NAUTILUS_ERROR_EXCEPTION => {
            let raised = RAISED.with(|raised| raised.take());
            let cause = raised.filter(|(raised, _)| *raised == message).map(|(_, cause)| cause);
            Error::Exception(Exception { message, cause })
        }
        sys::NAUTILUS_ERROR_VERIFICATION_FAILED | sys::NAUTILUS_ERROR_COMPILATION_FAILED => Error::Compile(message),
        sys::NAUTILUS_ERROR_LINK_FAILED => Error::Link(message),
        sys::NAUTILUS_ERROR_NOT_FOUND => Error::NotFound(message),
        sys::NAUTILUS_ERROR_UNAVAILABLE => Error::Unavailable(message),
        sys::NAUTILUS_ERROR_MAY_THROW => Error::MayThrow(message),
        sys::NAUTILUS_ERROR_INVALID_IMAGE => Error::InvalidImage(message),
        sys::NAUTILUS_ERROR_INTERNAL | sys::NAUTILUS_ERROR_OUT_OF_MEMORY => Error::Internal(message),
        _ => Error::Invalid(message),
    }
}

pub(crate) fn check(status: sys::NautilusStatus) -> Result<()> {
    if status == sys::NAUTILUS_OK as i32 {
        Ok(())
    } else {
        Err(last_error())
    }
}
