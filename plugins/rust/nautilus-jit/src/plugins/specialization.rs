//! The plugin `specialization`: facts that the optimizer can rely on, and code that is compiled again for what it has
//! seen.
use super::raw_intrinsic;
use crate::types::{operand, Integer, IntoVal};
use crate::val::Val;
use std::ops::RangeInclusive;

/// Tells the optimizer that `condition` is true.
///
/// # Safety
/// It is, whenever the compiled code gets here.
#[track_caller]
pub unsafe fn assume(condition: impl IntoVal<bool>) {
    raw_intrinsic("specialization.assume", &[operand(condition)]);
}
/// Tells the optimizer that the memory at `a` and that at `b` do not overlap.
///
/// # Safety
/// They are parts of different objects, whenever the compiled code gets here.
#[track_caller]
pub unsafe fn assume_separate<T: 'static, U: 'static>(a: Val<*mut T>, b: Val<*mut U>) {
    raw_intrinsic("specialization.assume_separate_storage", &[a.raw(), b.raw()]);
}
/// With the plugin `specialization`.
impl<T: Integer + crate::Castable> Val<T> {
    #[track_caller]
    fn assume_about(self, fact: &str, constants: &[T]) {
        let mut arguments = vec![self.cast::<i64>().raw()];
        arguments.extend(constants.iter().map(|&c| Val::from(c).cast::<i64>().raw()));
        raw_intrinsic(fact, &arguments);
    }
    /// Tells the optimizer that the value is in `range`.
    ///
    /// # Safety
    /// It is, whenever the compiled code gets here.
    #[track_caller]
    pub unsafe fn assume_range(self, range: RangeInclusive<T>) {
        self.assume_about("specialization.assume_range", &[*range.start(), *range.end()]);
    }
    /// Tells the optimizer that the value is `constant`.
    ///
    /// # Safety
    /// It is, whenever the compiled code gets here.
    #[track_caller]
    pub unsafe fn assume_constant(self, constant: T) {
        self.assume_about("specialization.assume_constant", &[constant]);
    }
    /// Tells the optimizer that the value is not 0, so that a division by it needs no check.
    ///
    /// # Safety
    /// It is not, whenever the compiled code gets here.
    #[track_caller]
    pub unsafe fn assume_nonzero(self) {
        self.assume_about("specialization.assume_nonzero", &[]);
    }
}
macro_rules! assume_aligned {
    ($($pointer:ident)*) => {$(
        /// With the plugin `specialization`.
        impl<T: 'static> Val<*$pointer T> {
            /// Tells the optimizer that the address is a multiple of `bytes`, a power of two.
            ///
            /// # Safety
            /// It is, whenever the compiled code gets here.
            #[track_caller]
            pub unsafe fn assume_aligned(self, bytes: usize) {
                if !bytes.is_power_of_two() || bytes > 1 << 30 {
                    crate::context::reject(format!("an alignment of {bytes} bytes"));
                }
                raw_intrinsic("specialization.assume_aligned", &[self.raw(), operand::<i32>(bytes as i32)]);
            }
        }
    )*};
}
assume_aligned!(const mut);

pub use super::speculation::{
    Assumption, BranchProfile, ConditionProfile, Event, Mode, Profiled, RangeProfile, Specialization,
    SpecializedFunction, SpecializedModule, ValueProfile,
};
