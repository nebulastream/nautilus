//! Rust API of [Nautilus](https://github.com/nebulastream/nautilus), a tracing JIT compiler.
//!
//! A function that is written with [`Val`] instead of numbers computes nothing when it runs: it describes what the
//! compiled function computes. An [`Engine`] makes machine code of it.
//!
//! ```no_run
//! use nautilus_jit::prelude::*;
//!
//! # fn main() -> nautilus_jit::Result<()> {
//! let engine = Engine::new()?;
//! let count_above = engine.compile_fn(|values: Slice<i64>, limit: Val<i64>| {
//!     let count = Var::new(0u64);
//!     values.for_each(|value| if_(value.gt(limit), || count.set(count + 1)));
//!     count.get()
//! })?;
//! assert_eq!(count_above.call(&[1, 5, 9], 4)?, 2);
//! # Ok(())
//! # }
//! ```
//!
//! | | |
//! |---|---|
//! | Values | [`Val`], [`Var`], [`select`] |
//! | Control flow | [`if_`], [`if_else`], [`while_`], [`loop_`], [`for_`], [`break_`], [`continue_`], [`return_`] |
//! | Memory | [`Slice`], [`SliceMut`], [`Ptr`], [`field!`], [`stack_slot`], [`constant_slice`] |
//! | Calls | [`invoke`], [`FunctionRef::call`], [`import`], [`symbol`] |
//! | Compiling | [`Engine`], [`Module`], [`Executable`], [`Function`], [`DirectFunction`], [`Options`] |
//! | Saving | [`Image`], [`Symbols`], [`Binding`], [`Object`] |
//! | Plugins of Nautilus | the modules `simd`, `specialization`, `gpu` and `profiling`, and methods of [`Val`] and [`Ptr`] with `std` and `builtin` |
//!
//! Host code that is not staged runs while the function is built. A Rust `for` over a fixed range unrolls the loop, and a
//! Rust `if` on a host value decides what is compiled.
//!
//! The guide is `docs/rust-api.md`. Each plugin of Nautilus is behind a feature of its name.
#![cfg_attr(docsrs, feature(doc_cfg))]

/// Calls a macro with `P1 p1 A1, P2 p2 A2, …`, names for a type, a value and the type of an argument, for every
/// number of parameters.
macro_rules! for_each_arity {
    ($macro:ident) => {
        $macro!();
        $macro!(P1 p1 A1);
        $macro!(P1 p1 A1, P2 p2 A2);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5, P6 p6 A6);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5, P6 p6 A6, P7 p7 A7);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5, P6 p6 A6, P7 p7 A7, P8 p8 A8);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5, P6 p6 A6, P7 p7 A7, P8 p8 A8, P9 p9 A9);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5, P6 p6 A6, P7 p7 A7, P8 p8 A8, P9 p9 A9, P10 p10 A10);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5, P6 p6 A6, P7 p7 A7, P8 p8 A8, P9 p9 A9, P10 p10 A10, P11 p11 A11);
        $macro!(P1 p1 A1, P2 p2 A2, P3 p3 A3, P4 p4 A4, P5 p5 A5, P6 p6 A6, P7 p7 A7, P8 p8 A8, P9 p9 A9, P10 p10 A10, P11 p11 A11, P12 p12 A12);
    };
}
pub(crate) use for_each_arity;

mod aot;
mod binding;
mod context;
mod control_flow;
mod engine;
mod error;
mod executable;
mod function;
mod image;
mod invoke;
mod module;
mod plugins;
mod ptr;
mod slice;
mod symbols;
mod types;
mod val;

pub use aot::{AotOptions, Object};
pub use binding::Binding;
pub use control_flow::{
    break_, continue_, for_, for_step, if_, if_else, loop_, return_, return_void, while_, Condition, Merge, Weighted,
};
pub use engine::{Engine, EngineBuilder, OptionValue, Options};
pub use error::{Error, Exception, Result};
pub use executable::{Executable, Promotion};
pub use function::{import, native, symbol, DirectFunction, Function, FunctionRef, Import, Signature, StagedFunction};
pub use image::{BindingInfo, Image, ImageInfo};
pub use invoke::{invoke, invoke_no_throw, invoke_with, Guarantees, NativeFn, NativeReturn, StagedArgs};
pub use module::Module;
#[allow(unused_imports)]
pub use plugins::*;
pub use ptr::{constant_slice, stack_array, stack_slot, ConstPtr, Ptr};
pub use slice::{IndexOutOfBounds, Slice, SliceMut};
pub use symbols::Symbols;
pub use types::{
    Bits, Castable, Float, HostReturn, Integer, IntoVal, Number, Param, SafeParam, Scalar, Signed, Staged, StagedReturn,
};
pub use val::{select, Val, Var};

/// Staged functions in the syntax of ordinary ones; see `docs/rust-api.md`.
#[cfg(feature = "macros")]
pub use nautilus_jit_macros::function;

// the examples of the guide are tests
#[cfg(all(doctest, feature = "macros", feature = "plugins"))]
#[doc = include_str!("../../../../docs/rust-api.md")]
struct Guide;

/// The C API that this crate is made on.
pub use nautilus_jit_sys as sys;

#[doc(hidden)]
pub mod __private {
    pub use crate::ptr::PointerTo;

    /// What `for x in …` of the attribute macro iterates over.
    #[diagnostic::on_unimplemented(
        message = "a staged `for` cannot iterate over `{Self}`",
        note = "it takes a range `a..b` or a slice; `#[host]` in front of the loop unrolls one over any iterator"
    )]
    pub trait ForEach {
        type Item: crate::Scalar;
        fn for_each(self, body: impl Fn(crate::Val<Self::Item>));
    }
    impl<T: crate::Castable> ForEach for crate::Slice<T> {
        type Item = T;
        #[track_caller]
        fn for_each(self, body: impl Fn(crate::Val<T>)) {
            self.for_each(body);
        }
    }
    impl<T: crate::Castable> ForEach for crate::SliceMut<T> {
        type Item = T;
        #[track_caller]
        fn for_each(self, body: impl Fn(crate::Val<T>)) {
            self.for_each(body);
        }
    }
    #[track_caller]
    pub fn for_each<I: ForEach>(values: I, body: impl Fn(crate::Val<I::Item>)) {
        values.for_each(body);
    }
}

/// What staged code uses, for `use nautilus_jit::prelude::*`.
pub mod prelude {
    pub use crate::{
        break_, constant_slice, continue_, field, for_, for_step, if_, if_else, invoke, invoke_no_throw, loop_,
        return_, return_void, select, stack_array, stack_slot, while_, Binding, ConstPtr, Engine, Executable, Function,
        FunctionRef, Module, Options, Ptr, Slice, SliceMut, Symbols, Val, Var,
    };
}
