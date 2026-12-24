//! Branches and loops of compiled code.
//!
//! The bodies are closures that run once, while the code is built. They are `Fn`, so that an assignment to a host
//! variable, which the compiled code would not repeat, does not compile:
//!
//! ```compile_fail
//! # use nautilus_jit::prelude::*;
//! fn f(n: Val<i64>) {
//!     let mut sum = Val::from(0i64);
//!     for_(0, n, |i| sum = sum + i); // a `Var` does this
//! }
//! ```
use crate::context::{current, scope, status, value};
use crate::sys;
use crate::types::{operand, HostReturn, Integer, IntoVal, Scalar};
use crate::val::{Val, Var};

/// What a branch or a loop tests: a `Val<bool>`, a `Var<bool>`, a `bool`, or one of them with a probability.
pub trait Condition {
    #[doc(hidden)]
    fn parts(self) -> (sys::NautilusValue, Option<f64>);
}
macro_rules! condition {
    ($($type:ty),*) => {$(
        impl Condition for $type {
            #[track_caller]
            fn parts(self) -> (sys::NautilusValue, Option<f64>) {
                (operand::<bool>(self), None)
            }
        }
    )*};
}
condition!(bool, Val<bool>, Var<bool>);

/// A condition of which it is known how often it holds.
#[derive(Clone, Copy, Debug)]
pub struct Weighted {
    condition: Val<bool>,
    probability: f64,
}
impl Condition for Weighted {
    fn parts(self) -> (sys::NautilusValue, Option<f64>) {
        (self.condition.raw(), Some(self.probability))
    }
}

impl Val<bool> {
    /// The condition with the probability, from 0 to 1, that it holds, for the branch or loop that tests it.
    pub fn with_probability(self, probability: f64) -> Weighted {
        Weighted {
            condition: self,
            probability,
        }
    }
    /// The condition, which almost always holds.
    pub fn likely(self) -> Weighted {
        self.with_probability(0.999)
    }
    /// The condition, which almost never holds.
    pub fn unlikely(self) -> Weighted {
        self.with_probability(0.001)
    }

    /// `self && other()`: computes the second only if the first holds. `a & b` computes both, which is often faster.
    #[track_caller]
    pub fn and(self, other: impl Fn() -> Val<bool>) -> Val<bool> {
        if_else(self, other, || Val::from(false))
    }
    /// `self || other()`: computes the second only if the first does not hold. `a | b` computes both.
    #[track_caller]
    pub fn or(self, other: impl Fn() -> Val<bool>) -> Val<bool> {
        if_else(self, || Val::from(true), other)
    }
}

#[track_caller]
fn begin_if(condition: impl Condition) {
    let (condition, probability) = condition.parts();
    // SAFETY: the function is being built, here and below
    status(match probability {
        None => unsafe { sys::nautilus_begin_if(current(), condition) },
        Some(p) => unsafe { sys::nautilus_begin_if_probability(current(), condition, p) },
    });
}

/// `if condition { then }`
#[track_caller]
pub fn if_(condition: impl Condition, then: impl Fn()) {
    begin_if(condition);
    scope(then);
    status(unsafe { sys::nautilus_end_if(current()) });
}

/// `if condition { then } else { otherwise }`, with the value of the arm that runs: nothing, a [`Val`], or a tuple.
///
/// ```no_run
/// # use nautilus_jit::prelude::*;
/// fn abs(x: Val<i64>) -> Val<i64> {
///     if_else(x.lt(0), || -x, || x)
/// }
/// ```
#[track_caller]
pub fn if_else<R: Merge>(condition: impl Condition, then: impl Fn() -> R, otherwise: impl Fn() -> R) -> R {
    let (condition, probability) = condition.parts();
    let slot = R::slot();
    status(match probability {
        None => unsafe { sys::nautilus_begin_if(current(), condition) },
        Some(p) => unsafe { sys::nautilus_begin_if_probability(current(), condition, p) },
    });
    scope(then).put(slot);
    status(unsafe { sys::nautilus_begin_else(current()) });
    scope(otherwise).put(slot);
    status(unsafe { sys::nautilus_end_if(current()) });
    R::take(slot)
}

/// What the arms of [`if_else`] can give: `()`, a [`Val`], or a tuple of them.
pub trait Merge: Sized {
    #[doc(hidden)]
    type Slot: Copy;
    #[doc(hidden)]
    fn slot() -> Self::Slot;
    #[doc(hidden)]
    fn put(self, slot: Self::Slot);
    #[doc(hidden)]
    fn take(slot: Self::Slot) -> Self;
}
impl Merge for () {
    type Slot = ();
    fn slot() {}
    fn put(self, _: ()) {}
    fn take(_: ()) {}
}
impl<T: Scalar> Merge for Val<T> {
    type Slot = Var<T>;
    #[track_caller]
    fn slot() -> Var<T> {
        Var::new(<T as HostReturn>::zero())
    }
    #[track_caller]
    fn put(self, slot: Var<T>) {
        slot.set(self);
    }
    #[track_caller]
    fn take(slot: Var<T>) -> Self {
        slot.get()
    }
}
macro_rules! merge_tuple {
    ($($name:ident $index:tt),*) => {
        impl<$($name: Merge),*> Merge for ($($name,)*) {
            type Slot = ($($name::Slot,)*);
            #[track_caller]
            fn slot() -> Self::Slot {
                ($($name::slot(),)*)
            }
            #[track_caller]
            fn put(self, slot: Self::Slot) {
                $(self.$index.put(slot.$index);)*
            }
            #[track_caller]
            fn take(slot: Self::Slot) -> Self {
                ($($name::take(slot.$index),)*)
            }
        }
    };
}
merge_tuple!(A 0);
merge_tuple!(A 0, B 1);
merge_tuple!(A 0, B 1, C 2);
merge_tuple!(A 0, B 1, C 2, D 3);

/// `while condition { body }`. The condition is a closure, because it is computed again before every iteration.
#[track_caller]
pub fn while_<C: Condition>(condition: impl Fn() -> C, body: impl Fn()) {
    status(unsafe { sys::nautilus_begin_loop(current()) });
    let (condition, probability) = scope(condition).parts();
    status(match probability {
        None => unsafe { sys::nautilus_loop_while(current(), condition) },
        Some(p) => unsafe { sys::nautilus_loop_while_probability(current(), condition, p) },
    });
    scope(body);
    status(unsafe { sys::nautilus_end_loop(current()) });
}

/// `loop { body }`, which [`break_`] and [`return_`] leave.
#[track_caller]
pub fn loop_(body: impl Fn()) {
    while_(|| true, body);
}

/// `for i in begin..end { body(i) }`
#[track_caller]
pub fn for_<T: Integer>(begin: impl IntoVal<T>, end: impl IntoVal<T>, body: impl Fn(Val<T>)) {
    for_step(begin, end, T::from_bits64(1), body);
}

/// `for (i = begin; i < end; i += step) { body(i) }`
#[track_caller]
pub fn for_step<T: Integer>(
    begin: impl IntoVal<T>,
    end: impl IntoVal<T>,
    step: impl IntoVal<T>,
    body: impl Fn(Val<T>),
) {
    // the bounds are those of now, also if they are variables that the body changes
    let (begin, end, step) = (begin.into_val().raw(), end.into_val().raw(), step.into_val().raw());
    let index = value(unsafe { sys::nautilus_begin_for(current(), begin, end, step) });
    scope(|| body(Val::from_raw(index)));
    status(unsafe { sys::nautilus_end_for(current()) });
}

/// Leaves the innermost loop. The rest of the closure still runs while the code is built, but what it records cannot be
/// reached.
#[track_caller]
pub fn break_() {
    status(unsafe { sys::nautilus_build_break(current()) });
}

/// Starts the next iteration of the innermost loop.
#[track_caller]
pub fn continue_() {
    status(unsafe { sys::nautilus_build_continue(current()) });
}

/// Returns `result` from the compiled function, from inside of any construct.
#[track_caller]
pub fn return_<T: Scalar>(result: impl IntoVal<T>) {
    status(unsafe { sys::nautilus_build_return(current(), operand(result)) });
}

/// Returns from a compiled function that returns nothing.
#[track_caller]
pub fn return_void() {
    status(unsafe { sys::nautilus_build_return_void(current()) });
}
