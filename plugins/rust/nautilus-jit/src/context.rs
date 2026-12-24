//! The function that is being built on this thread. Values and control flow refer to it, so that staged code needs no
//! builder argument.
use crate::sys;
use std::any::Any;
use std::cell::RefCell;
use std::panic::Location;
use std::sync::Arc;

/// Memory that compiled code refers to.
pub(crate) type Shared = Arc<dyn Any + Send + Sync>;

/// The module of a function that is being built.
#[derive(Clone, Copy)]
pub(crate) struct Within {
    pub id: u64,
    #[cfg_attr(not(feature = "gpu"), allow(dead_code))]
    pub raw: sys::NautilusModuleRef,
}

struct Building {
    function: sys::NautilusFunctionRef,
    module: Within,
    /// What the code refers to by address.
    keep: Vec<Shared>,
    failed_at: Option<&'static Location<'static>>,
    /// An error that this crate found, which the library does not know of.
    error: Option<String>,
    /// Whether this is the code behind a failed guard, where speculating again is not worth it.
    #[cfg_attr(not(feature = "specialization"), allow(dead_code))]
    generic: bool,
}

// a stack: a body may build a function of another module
thread_local!(static BUILDING: RefCell<Vec<Building>> = const { RefCell::new(Vec::new()) });

#[track_caller]
fn with<R>(f: impl FnOnce(&mut Building) -> R) -> R {
    let place = Location::caller();
    BUILDING.with(|building| match building.borrow_mut().last_mut() {
        Some(building) => f(building),
        None => panic!("a staged value or construct is used at {place}, outside of a function that is being built"),
    })
}

/// The function that is being built.
#[track_caller]
pub(crate) fn current() -> sys::NautilusFunctionRef {
    with(|building| building.function)
}

/// The module that the function is in.
#[track_caller]
pub(crate) fn current_module() -> Within {
    with(|building| building.module)
}

/// Keeps something alive for as long as the code of the function.
#[cfg(feature = "specialization")]
#[track_caller]
pub(crate) fn keep(memory: Shared) {
    with(|building| {
        if !building.keep.iter().any(|kept| Arc::ptr_eq(kept, &memory)) {
            building.keep.push(memory);
        }
    });
}

/// Remembers the place of the first builder call that fails; the library keeps its error.
#[track_caller]
pub(crate) fn value(value: sys::NautilusValue) -> sys::NautilusValue {
    if value.function == 0 {
        failed();
    }
    value
}

/// `value` for a call that returns a status.
#[track_caller]
pub(crate) fn status(status: sys::NautilusStatus) {
    if status != sys::NAUTILUS_OK as i32 {
        failed();
    }
}

#[track_caller]
fn failed() {
    let place = Location::caller();
    with(|building| {
        building.failed_at.get_or_insert(place);
    });
}

/// Makes the function fail with an error that the library would not find.
#[track_caller]
pub(crate) fn reject(message: impl Into<String>) {
    let place = Location::caller();
    with(|building| {
        if building.failed_at.is_none() {
            building.failed_at = Some(place);
            building.error = Some(message.into());
        }
    });
}

/// Runs `body` with the code it builds marked as generic, or not.
#[cfg(feature = "specialization")]
pub(crate) fn with_generic<R>(generic: bool, body: impl FnOnce() -> R) -> R {
    let outer = with(|building| std::mem::replace(&mut building.generic, generic));
    let result = body();
    with(|building| building.generic = outer);
    result
}
#[cfg(feature = "specialization")]
pub(crate) fn is_generic() -> bool {
    with(|building| building.generic)
}
#[cfg(feature = "specialization")]
pub(crate) fn become_generic() {
    with(|building| building.generic = true);
}
/// Runs an arm of a branch or the body of a loop: a guard that fails in it makes no more than the rest of it generic.
pub(crate) fn scope<R>(body: impl FnOnce() -> R) -> R {
    #[cfg(feature = "specialization")]
    return with_generic(is_generic(), body);
    #[cfg(not(feature = "specialization"))]
    body()
}

/// What became of a function.
#[derive(Default)]
pub(crate) struct Outcome {
    /// The first place that failed.
    pub failed_at: Option<&'static Location<'static>>,
    /// The error, if the library does not have it.
    pub error: Option<String>,
    pub keep: Vec<Shared>,
}

/// Runs `body`, which builds `function`.
pub(crate) fn build(function: sys::NautilusFunctionRef, module: Within, body: impl FnOnce()) -> Outcome {
    struct Pop;
    impl Drop for Pop {
        fn drop(&mut self) {
            BUILDING.with(|building| building.borrow_mut().pop());
        }
    }
    BUILDING.with(|building| {
        building.borrow_mut().push(Building {
            function,
            module,
            keep: Vec::new(),
            failed_at: None,
            error: None,
            generic: false,
        });
    });
    let _pop = Pop; // also if the body panics
    body();
    with(|building| Outcome {
        failed_at: building.failed_at,
        error: building.error.take(),
        keep: std::mem::take(&mut building.keep),
    })
}
