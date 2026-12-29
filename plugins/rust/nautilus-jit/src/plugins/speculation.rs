//! Profiles and modules that are compiled again for what the profiles have seen.
use crate::context::{current, is_generic, keep, status, value, with_generic, Shared};
use crate::control_flow::{if_else, Merge, Weighted};
use crate::engine::{Engine, Options};
use crate::error::{check, last_error, owned_text, string_ref, text, Error, Result};
use crate::executable::milliseconds;
use crate::function::{call, Signature, StagedFunction};
use crate::module::{Declared, Module};
use crate::sys;
use crate::types::{operand, Castable, HostReturn, Integer, IntoVal, Param, SafeParam, Scalar, Words};
use crate::val::Val;
use std::any::TypeId;
use std::fmt;
use std::marker::PhantomData;
use std::panic::{catch_unwind, AssertUnwindSafe, Location};
use std::sync::{Arc, Mutex, MutexGuard, PoisonError};
use std::time::Duration;

/// The object of the library, whose address the compiled code has. Modules and executables keep it alive.
struct RawProfile(sys::NautilusProfileRef);
// SAFETY: any thread may use it (nautilus/c/specialization.h)
unsafe impl Send for RawProfile {}
unsafe impl Sync for RawProfile {}
impl Drop for RawProfile {
    fn drop(&mut self) {
        // SAFETY: it is ours, and no code refers to it any more
        unsafe { sys::nautilus_profile_dispose(self.0) };
    }
}
#[derive(Clone)]
struct Profile(Arc<RawProfile>);
impl Profile {
    fn new(kind: u32, r#type: sys::NautilusType) -> Self {
        // SAFETY: it only takes numbers
        let raw = unsafe { sys::nautilus_profile_create(kind as i32, r#type) };
        assert!(!raw.is_null(), "{}", last_error());
        Profile(Arc::new(RawProfile(raw)))
    }
    fn raw(&self) -> sys::NautilusProfileRef {
        self.0 .0
    }

    /// What the code that is being built does here.
    #[track_caller]
    fn decide(&self, max_values: u32) -> sys::NautilusSpeculation {
        keep(self.0.clone());
        let place = Location::caller();
        // SAFETY: zeros are a valid one, and the profile is alive
        unsafe {
            let mut decision: sys::NautilusSpeculation = std::mem::zeroed();
            let file = string_ref(place.file());
            status(sys::nautilus_profile_decide(
                self.raw(),
                max_values,
                file,
                place.line(),
                &mut decision,
            ));
            // behind a failed guard another one is not worth it
            if is_generic() && decision.action == sys::NAUTILUS_SPECULATION_GUARD as i32 {
                decision.action = sys::NAUTILUS_SPECULATION_NOTHING as i32;
            }
            decision
        }
    }
    #[track_caller]
    fn record(&self, value: sys::NautilusValue) {
        // SAFETY: the function is being built
        status(unsafe { sys::nautilus_build_profile_record(current(), self.raw(), value) });
    }
    /// Records, and builds the code behind a failed guard.
    #[track_caller]
    fn miss<R>(&self, value: sys::NautilusValue, generic: impl FnOnce() -> R) -> R {
        self.record(value);
        with_generic(true, generic)
    }
}
const NO_VALUE: sys::NautilusValue = sys::NautilusValue { id: 0, function: 0 };

fn guards(decision: &sys::NautilusSpeculation) -> bool {
    decision.action == sys::NAUTILUS_SPECULATION_GUARD as i32
}
fn records(decision: &sys::NautilusSpeculation) -> bool {
    decision.action == sys::NAUTILUS_SPECULATION_RECORD as i32
}
#[track_caller]
fn expected(condition: Val<bool>) -> Weighted {
    condition.with_probability(1.0)
}

/// A type whose values a [`ValueProfile`] can tell apart: the integers and the raw pointers.
pub trait Profiled: Scalar {
    #[doc(hidden)]
    fn from_profile(bits: u64) -> Self;
}
impl<T: Integer> Profiled for T {
    fn from_profile(bits: u64) -> Self {
        T::from_bits64(bits)
    }
}
impl<T: 'static> Profiled for *const T {
    fn from_profile(bits: u64) -> Self {
        std::ptr::with_exposed_provenance(bits as usize)
    }
}
impl<T: 'static> Profiled for *mut T {
    fn from_profile(bits: u64) -> Self {
        std::ptr::with_exposed_provenance_mut(bits as usize)
    }
}

macro_rules! profile {
    ($($(#[$doc:meta])* $name:ident $([$type:ident: $bound:path])?, $kind:ident, $machine:expr;)*) => {$(
        $(#[$doc])*
        ///
        /// It is a handle: clones are the same profile, which lives as long as code that uses it.
        pub struct $name$(<$type>)?(Profile, PhantomData<fn() -> ($($type,)?)>);
        impl$(<$type: $bound>)? $name$(<$type>)? {
            /// One that has seen nothing yet.
            pub fn new() -> Self {
                $name(Profile::new(sys::$kind, $machine), PhantomData)
            }
        }
        impl$(<$type: $bound>)? Default for $name$(<$type>)? {
            fn default() -> Self {
                Self::new()
            }
        }
        impl$(<$type>)? Clone for $name$(<$type>)? {
            fn clone(&self) -> Self {
                $name(self.0.clone(), PhantomData)
            }
        }
        impl$(<$type>)? fmt::Debug for $name$(<$type>)? {
            fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
                write!(f, "{}({:?})", stringify!($name), self.0.raw())
            }
        }
    )*};
}
const VOID: sys::NautilusType = sys::NAUTILUS_TYPE_VOID as sys::NautilusType;
profile! {
    /// Which values something has: one, up to four, or any.
    ValueProfile[T: Profiled], NAUTILUS_PROFILE_VALUE, T::TYPE;
    /// Between which bounds the values of an integer are.
    RangeProfile[T: Integer], NAUTILUS_PROFILE_RANGE, T::TYPE;
    /// Which way a condition goes.
    ConditionProfile, NAUTILUS_PROFILE_CONDITION, VOID;
    /// Whether code runs that is expected not to.
    BranchProfile, NAUTILUS_PROFILE_BRANCH, VOID;
    /// A fact that holds until someone [invalidates](Self::invalidate) it.
    Assumption, NAUTILUS_PROFILE_ASSUMPTION, VOID;
}

impl<T: Profiled> ValueProfile<T> {
    /// `rest(value)`. If one value was seen, the compiled code checks for it, and is `rest` of that constant; else `rest`
    /// is built once more for any value.
    #[track_caller]
    pub fn speculate<R: Merge>(&self, value: impl IntoVal<T>, rest: impl Fn(Val<T>) -> R) -> R {
        let value = value.into_val();
        let decision = self.0.decide(1);
        if guards(&decision) {
            let constant = T::from_profile(decision.values[0]);
            return if_else(
                expected(value.eq(constant)),
                || rest(Val::from(constant)),
                || self.0.miss(value.raw(), || rest(value)),
            );
        }
        if records(&decision) {
            self.0.record(value.raw());
        }
        rest(value)
    }

    /// Code for each of up to four values that were seen, `on_value(c)` with a constant of the host, and
    /// `any(value)` for the others. The two must do the same for the same value.
    #[track_caller]
    pub fn dispatch<R: Merge>(
        &self,
        value: impl IntoVal<T>,
        on_value: impl Fn(T) -> R,
        any: impl Fn(Val<T>) -> R,
    ) -> R {
        let value = value.into_val();
        let decision = self.0.decide(4);
        if guards(&decision) {
            let constants = &decision.values[..decision.value_count as usize];
            return self.cases(value, constants, &on_value, &any);
        }
        if records(&decision) {
            self.0.record(value.raw());
        }
        any(value)
    }
    #[track_caller]
    fn cases<R: Merge>(
        &self,
        value: Val<T>,
        constants: &[u64],
        on_value: &dyn Fn(T) -> R,
        any: &dyn Fn(Val<T>) -> R,
    ) -> R {
        let [first, others @ ..] = constants else {
            return self.0.miss(value.raw(), || any(value));
        };
        let constant = T::from_profile(*first);
        let is_first = value.eq(constant);
        // the last one is guarded, the ones before are as likely as not
        let probability = if others.is_empty() { 1.0 } else { 0.5 };
        if_else(
            is_first.with_probability(probability),
            || on_value(constant),
            || self.cases(value, others, on_value, any),
        )
    }
}

impl<T: Integer + Castable> RangeProfile<T> {
    /// `rest(value)`. The compiled code checks that the value is between the bounds that were seen, rounded outward to 0,
    /// 1 and powers of two, and `rest` is optimized for that; else `rest` is built once more for any value.
    #[track_caller]
    pub fn speculate<R: Merge>(&self, value: impl IntoVal<T>, rest: impl Fn(Val<T>) -> R) -> R {
        let value = value.into_val();
        let decision = self.0.decide(1);
        if guards(&decision) {
            let (low, high) = (decision.values[0], decision.values[1]);
            let above = || value.ge(T::from_bits64(low));
            let below = || value.le(T::from_bits64(high));
            let inside = match (decision.check_low, decision.check_high) {
                (true, true) => above() & below(),
                (true, false) => above(),
                _ => below(),
            };
            return if_else(
                expected(inside),
                || {
                    // the hint takes numbers with a sign
                    if low as i64 <= high as i64 {
                        // SAFETY: it was checked
                        unsafe { value.assume_range(T::from_bits64(low)..=T::from_bits64(high)) };
                    }
                    rest(value)
                },
                || self.0.miss(value.raw(), || rest(value)),
            );
        }
        if records(&decision) {
            self.0.record(value.raw());
        }
        rest(value)
    }
}

impl ConditionProfile {
    /// The condition with the probability that was measured. No guard.
    #[track_caller]
    pub fn eval(&self, condition: impl IntoVal<bool>) -> Weighted {
        let condition = condition.into_val();
        let decision = self.0.decide(1);
        if records(&decision) {
            self.0.record(condition.raw());
        }
        // an unknown probability is that of a condition without one
        let known = decision.probability >= 0.0;
        condition.with_probability(if known { decision.probability } else { 0.5 })
    }

    /// [`if_else`](crate::if_else). If the condition only ever went one way, the other one is behind a guard.
    #[track_caller]
    pub fn if_else<R: Merge>(
        &self,
        condition: impl IntoVal<bool>,
        then: impl Fn() -> R,
        otherwise: impl Fn() -> R,
    ) -> R {
        let condition = condition.into_val();
        let decision = self.0.decide(1);
        if guards(&decision) {
            return if decision.values[0] != 0 {
                if_else(expected(condition), then, || self.0.miss(condition.raw(), &otherwise))
            } else {
                let condition = condition.with_probability(0.0);
                let miss = || self.0.miss(operand(true), &then);
                if_else(condition, miss, otherwise)
            };
        }
        if_else(self.eval(condition), then, otherwise)
    }
    /// [`if_`](crate::if_), as [`if_else`](Self::if_else) without the other arm.
    #[track_caller]
    pub fn if_(&self, condition: impl IntoVal<bool>, then: impl Fn()) {
        self.if_else(condition, then, || ());
    }
}

impl BranchProfile {
    /// Called first in an arm that is expected not to run, such as that of an error: the rest of the arm is not
    /// specialized, and reaching it counts as a failed guard until the code is compiled again.
    #[track_caller]
    pub fn enter(&self) {
        let decision = self.0.decide(1);
        if records(&decision) || guards(&decision) {
            self.0.record(NO_VALUE);
            crate::context::become_generic();
        }
    }
}

impl Assumption {
    /// `fast()` while the fact holds, which one load and a predicted branch check, else `general()`. In code that is
    /// compiled after the invalidation there is only `general`.
    ///
    /// Code that has asked goes on until it asks again: ask in every iteration of a long loop.
    #[track_caller]
    pub fn if_valid<R: Merge>(&self, fast: impl Fn() -> R, general: impl Fn() -> R) -> R {
        let decision = self.0.decide(1);
        if !self.is_valid() {
            return general(); // for good
        }
        // SAFETY: the function is being built, and keeps the assumption
        let holds = Val::from_raw(value(unsafe {
            sys::nautilus_build_assumption_holds(current(), self.0.raw())
        }));
        let missed = || {
            if guards(&decision) {
                self.0.miss(NO_VALUE, &general)
            } else {
                general()
            }
        };
        if_else(expected(holds), fast, missed)
    }
    /// The fact does not hold any more, for good. Any thread may call it.
    pub fn invalidate(&self) {
        // SAFETY: it is an assumption, and alive, here and below
        let status = unsafe { sys::nautilus_assumption_invalidate(self.0.raw()) };
        debug_assert_eq!(status, sys::NAUTILUS_OK as i32);
    }
    /// Whether it holds now.
    pub fn is_valid(&self) -> bool {
        unsafe { sys::nautilus_assumption_is_valid(self.0.raw()) }
    }
}

/// What a version of a specialized module was compiled for.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Mode {
    /// It records what happens.
    Profile,
    /// It is made for what was recorded.
    Speculate,
    /// It does neither, for good.
    Generic,
}
fn mode(raw: sys::NautilusSpecializationMode) -> Mode {
    match raw as u32 {
        sys::NAUTILUS_SPECIALIZATION_PROFILE => Mode::Profile,
        sys::NAUTILUS_SPECIALIZATION_SPECULATE => Mode::Speculate,
        _ => Mode::Generic,
    }
}

/// The end of a compilation, for [`Specialization::listener`].
#[derive(Clone, Debug)]
#[non_exhaustive]
pub struct Event {
    /// What the version was compiled for.
    pub mode: Mode,
    /// How long it took.
    pub duration: Duration,
    /// Why it failed, or `None` if the version is in use.
    pub error: Option<String>,
    /// Whether this was the last compilation.
    pub is_final: bool,
}

type Build = Box<dyn Fn(&mut Module) -> Result<()> + Send + Sync>;
type Listener = Box<dyn Fn(&Event) + Send + Sync>;

/// How a module is compiled again and again: settings, and then [`compile`](Self::compile) or
/// [`compile_fn`](Self::compile_fn).
///
/// ```no_run
/// # use nautilus_jit::prelude::*;
/// use nautilus_jit::specialization::{Specialization, ValueProfile};
///
/// # fn main() -> nautilus_jit::Result<()> {
/// let operator = ValueProfile::<i32>::new();
/// let filter = Specialization::new().compile_fn(&Engine::new()?, move |code: Val<i32>, x: Val<i64>| {
///     operator.speculate(code, |code| {
///         if_else(code.eq(0), || x + 1, || if_else(code.eq(1), || x * 2, || x))
///     })
/// })?;
/// filter.call(1, 5)?; // a normal call, from any thread
/// # Ok(())
/// # }
/// ```
#[must_use = "`compile` or `compile_fn` compiles"]
pub struct Specialization {
    settings: sys::NautilusSpecializationSettings,
    name: String,
    listener: Option<Listener>,
    options: Option<Options>,
}
impl fmt::Debug for Specialization {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "Specialization({:?})", self.name)
    }
}
impl Default for Specialization {
    fn default() -> Self {
        Specialization::new()
    }
}
impl Specialization {
    /// The defaults, over which the options `specialization.*` of the engine win.
    pub fn new() -> Self {
        // SAFETY: zeros are valid settings, which the library then fills
        let settings = unsafe {
            let mut settings = std::mem::zeroed();
            sys::nautilus_specialization_settings_init(&mut settings);
            settings
        };
        Specialization {
            settings,
            name: String::new(),
            listener: None,
            options: None,
        }
    }
    /// The calls of the version that records before the first specialization: 1000.
    pub fn warmup_calls(mut self, calls: u64) -> Self {
        self.settings.warmup_calls = calls;
        self
    }
    /// The failed guards after which a version is replaced: 16.
    pub fn deoptimization_threshold(mut self, failures: u64) -> Self {
        self.settings.deoptimization_threshold = failures;
        self
    }
    /// The specialized versions after which the code becomes generic for good: 8.
    pub fn max_specializations(mut self, versions: u32) -> Self {
        self.settings.max_specializations = versions;
        self
    }
    /// The failed compilations in a row after which the code is compiled without speculation: 3.
    pub fn max_failures(mut self, failures: u32) -> Self {
        self.settings.max_failures = failures;
        self
    }
    /// Whether another thread compiles: `true`. With `false` the call that reaches a threshold does.
    pub fn background(mut self, background: bool) -> Self {
        self.settings.background = background;
        self
    }
    /// Whether the counts lead to a compilation: `true`. With `false` only
    /// [`specialize`](SpecializedModule::specialize) does.
    pub fn automatic(mut self, automatic: bool) -> Self {
        self.settings.automatic = automatic;
        self
    }
    /// With `false` there is one version, without profiles and guards.
    pub fn enabled(mut self, enabled: bool) -> Self {
        self.settings.enabled = enabled;
        self
    }
    /// A name for logs and reports.
    pub fn name(mut self, name: &str) -> Self {
        name.clone_into(&mut self.name);
        self
    }
    /// Called at the end of every compilation, by the thread that compiled. A panic in it aborts the process.
    pub fn listener(mut self, listener: impl Fn(&Event) + Send + Sync + 'static) -> Self {
        self.listener = Some(Box::new(listener));
        self
    }
    /// Options for every version, layered on those of the engine.
    pub fn options(mut self, options: Options) -> Self {
        self.options = Some(options);
        self
    }

    /// Compiles the first version, which records the profiles. `build` adds the functions to an empty module. It runs once
    /// for each version, later ones on another thread, and always has to make the same exported functions.
    pub fn compile(
        mut self,
        engine: &Engine,
        build: impl Fn(&mut Module) -> Result<()> + Send + Sync + 'static,
    ) -> Result<SpecializedModule> {
        let place = Box::new(Versions {
            build: Box::new(build),
            state: Mutex::new(BuildState::default()),
            listener: self.listener.take(),
            _options: self.options.take(),
        });
        let user = std::ptr::from_ref::<Versions>(&place).cast_mut().cast();
        if !self.name.is_empty() {
            self.settings.name = string_ref(&self.name);
        }
        if place.listener.is_some() {
            self.settings.listener = Some(notify);
            self.settings.listener_user = user;
        }
        let overrides = place._options.as_ref().map_or(std::ptr::null_mut(), Options::raw);
        // SAFETY: `State` keeps the engine and what `user` points to for as long as the module
        let raw = unsafe {
            sys::nautilus_specialized_create(engine.raw(), Some(build_version), user, &self.settings, overrides)
        };
        if raw.is_null() {
            let error = last_error();
            // the error of the builder says more than its text
            return Err(place.state().failure.take().unwrap_or(error));
        }
        Ok(SpecializedModule(Arc::new(State {
            raw,
            versions: place,
            _engine: engine.clone(),
        })))
    }

    /// [`compile`](Self::compile) for a single function.
    pub fn compile_fn<Args, F>(self, engine: &Engine, body: F) -> Result<SpecializedFunction<F::Signature>>
    where
        F: StagedFunction<Args> + Send + Sync + 'static,
    {
        let module = self.compile(engine, move |module| {
            let function = module.declare::<F::Signature>("execute")?;
            module.define(function, ByReference(&body, PhantomData::<fn(Args)>))
        })?;
        module.function("execute")
    }
}

/// A body that is built more than once.
struct ByReference<'a, F, Args>(&'a F, PhantomData<fn(Args)>);
impl<Args, F: StagedFunction<Args>> StagedFunction<ByReferenceArgs<Args>> for ByReference<'_, F, Args> {
    type Signature = F::Signature;
    unsafe fn build(&self) {
        // SAFETY: the caller promises it, for the same signature
        unsafe { self.0.build() };
    }
}
struct ByReferenceArgs<Args>(PhantomData<Args>);

#[derive(Default)]
struct BuildState {
    /// Why the last version could not be built, as the library gets it and for the caller.
    message: String,
    failure: Option<Error>,
    /// What the code of all versions refers to, and the functions of the first.
    keep: Vec<Shared>,
    functions: Option<Vec<Declared>>,
}
/// What the callbacks get.
struct Versions {
    build: Build,
    state: Mutex<BuildState>,
    listener: Option<Listener>,
    _options: Option<Options>,
}
impl Versions {
    fn state(&self) -> MutexGuard<'_, BuildState> {
        self.state.lock().unwrap_or_else(PoisonError::into_inner)
    }

    fn version(&self) -> Result<sys::NautilusModuleRef> {
        let mut module = Module::new();
        match catch_unwind(AssertUnwindSafe(|| (self.build)(&mut module))) {
            Ok(result) => result?,
            Err(payload) => {
                let text = payload.downcast_ref::<&str>().map(|text| (*text).to_owned());
                let text = text.or_else(|| payload.downcast_ref::<String>().cloned());
                let text = text.unwrap_or_else(|| "(no message)".to_owned());
                return Err(Error::Compile(format!("the builder panicked: {text}")));
            }
        }
        let mut state = self.state();
        if let Some(first) = &state.functions {
            // the callers have the functions of the first version
            let same = |a: &&Declared| {
                let other = module.functions().iter().find(|b| a.name == b.name);
                other.is_none_or(|b| a.signature == b.signature)
            };
            if let Some(changed) = first.iter().find(|function| !same(function)) {
                let message = format!("`{}` has another signature than in the first version", changed.name);
                return Err(Error::Invalid(message));
            }
        }
        let (raw, functions, keep) = module.into_parts();
        state.functions.get_or_insert(functions);
        for memory in keep {
            if !state.keep.iter().any(|kept| Arc::ptr_eq(kept, &memory)) {
                state.keep.push(memory);
            }
        }
        Ok(raw)
    }
}

unsafe extern "C" fn build_version(
    user: *mut std::ffi::c_void,
    error: *mut sys::NautilusStringRef,
) -> sys::NautilusModuleRef {
    // SAFETY: `Specialization::compile` passed it, and `State` keeps it
    let versions = unsafe { &*user.cast::<Versions>() };
    match versions.version() {
        Ok(module) => module,
        Err(failure) => {
            let mut state = versions.state();
            state.message = failure.to_string();
            state.failure = Some(failure);
            // SAFETY: the message stays until the next call, and the pointer is valid
            unsafe { *error = string_ref(&state.message) };
            std::ptr::null_mut()
        }
    }
}
unsafe extern "C" fn notify(
    user: *mut std::ffi::c_void,
    raw_mode: sys::NautilusSpecializationMode,
    nanoseconds: u64,
    error: sys::NautilusStringRef,
    is_final: bool,
) {
    // SAFETY: as above, and the string is valid during the call
    let (versions, error) = unsafe { (&*user.cast::<Versions>(), text(error)) };
    if let Some(listener) = &versions.listener {
        listener(&Event {
            mode: mode(raw_mode),
            duration: Duration::from_nanos(nanoseconds),
            error: (!error.is_empty()).then_some(error),
            is_final,
        });
    }
}

struct State {
    raw: sys::NautilusSpecializedRef,
    // dropped after the code, which `drop` disposes
    versions: Box<Versions>,
    _engine: Engine,
}
// SAFETY: several threads may call the functions and ask for a version, and what is inside is `Send` and `Sync`
unsafe impl Send for State {}
unsafe impl Sync for State {}
impl Drop for State {
    fn drop(&mut self) {
        // SAFETY: no call is running, because it would borrow this
        unsafe { sys::nautilus_specialized_dispose(self.raw) };
    }
}

/// A module whose code is replaced by versions for what its profiles have seen. It is cheap to clone, and can be used from
/// several threads.
#[derive(Clone)]
pub struct SpecializedModule(Arc<State>);
impl fmt::Debug for SpecializedModule {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "SpecializedModule({:?}, {} specializations)",
            self.mode(),
            self.specializations()
        )
    }
}
impl SpecializedModule {
    /// The exported function `name`. The signature is checked.
    pub fn function<S: Signature>(&self, name: &str) -> Result<SpecializedFunction<S>> {
        let mut index = 0;
        // SAFETY: the module is alive, here and below
        check(unsafe { sys::nautilus_specialized_find(self.0.raw, string_ref(name), &mut index) })?;
        let state = self.0.versions.state();
        let declared = state
            .functions
            .iter()
            .flatten()
            .find(|function| *function.name == *name);
        match declared {
            Some(function) if function.signature == TypeId::of::<S>() => {}
            other => {
                return Err(Error::Signature {
                    function: name.to_owned(),
                    expected: std::any::type_name::<S>().to_owned(),
                    found: other.map_or_else(String::new, |function| function.signature_name.to_owned()),
                })
            }
        }
        drop(state);
        Ok(SpecializedFunction {
            module: self.clone(),
            index,
            signature: PhantomData,
        })
    }

    /// Compiles for what the profiles have seen so far, on this thread.
    pub fn specialize(&self) -> Result<()> {
        check(unsafe { sys::nautilus_specialized_specialize(self.0.raw) })
    }
    /// Waits until no compilation is queued or running, for at most `timeout` if there is one. Returns `false` if the time
    /// was over first.
    pub fn wait(&self, timeout: Option<Duration>) -> bool {
        unsafe { sys::nautilus_specialized_wait(self.0.raw, milliseconds(timeout)) }
    }
    /// What the version in use was compiled for.
    pub fn mode(&self) -> Mode {
        mode(unsafe { sys::nautilus_specialized_mode(self.0.raw) })
    }
    /// How often it was compiled for its profiles.
    pub fn specializations(&self) -> u32 {
        unsafe { sys::nautilus_specialized_specializations(self.0.raw) }
    }
    /// How many guards have failed.
    pub fn deoptimizations(&self) -> u64 {
        unsafe { sys::nautilus_specialized_deoptimizations(self.0.raw) }
    }
    /// What it is doing, and what the code relies on.
    pub fn explain(&self) -> Result<String> {
        owned_text(|out| unsafe { sys::nautilus_specialized_explain(self.0.raw, out) })
    }
    /// Frees the versions that were replaced, and returns their number. Otherwise they stay until the module is dropped.
    ///
    /// # Safety
    /// No thread is calling a function of the module.
    pub unsafe fn release_replaced(&self) -> usize {
        // SAFETY: the caller promises it
        unsafe { sys::nautilus_specialized_release_replaced(self.0.raw) }
    }
}

/// A function of a [`SpecializedModule`]. Each call runs the best version there is.
pub struct SpecializedFunction<S> {
    module: SpecializedModule,
    index: usize,
    signature: PhantomData<fn() -> S>,
}
impl<S> Clone for SpecializedFunction<S> {
    fn clone(&self) -> Self {
        SpecializedFunction {
            module: self.module.clone(),
            index: self.index,
            signature: PhantomData,
        }
    }
}
impl<S> fmt::Debug for SpecializedFunction<S> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(
            f,
            "SpecializedFunction<{}>({:?})",
            std::any::type_name::<S>(),
            self.module
        )
    }
}
impl<S> SpecializedFunction<S> {
    /// The module, which has the state of the specialization.
    pub fn module(&self) -> &SpecializedModule {
        &self.module
    }
}

macro_rules! specialized_function {
    ($($name:ident $x:ident $argument:ident),*) => {
        impl<$($name: SafeParam,)* R: HostReturn> SpecializedFunction<fn($($name),*) -> R> {
            /// Runs the compiled code. A call that reaches a threshold asks for another version.
            #[inline]
            #[allow(clippy::too_many_arguments)]
            pub fn call(&self, $($x: $name::Host<'_>),*) -> Result<R> {
                // SAFETY: the parameters are of types that safe code can pass
                unsafe { self.call_unchecked($($x),*) }
            }
        }
        impl<$($name: Param,)* R: HostReturn> SpecializedFunction<fn($($name),*) -> R> {
            /// [`call`](Self::call) for a function with raw pointers.
            ///
            /// # Safety
            /// The pointers are what the compiled function needs them to be.
            #[inline]
            #[allow(clippy::too_many_arguments)]
            pub unsafe fn call_unchecked(&self, $($x: $name::Host<'_>),*) -> Result<R> {
                #[allow(unused_mut)]
                let mut words = Words::new();
                $($name::push($x, &mut words);)*
                // SAFETY: the signature is that of every version, and the module is borrowed during the call
                unsafe { call(sys::nautilus_specialized_enter(self.module.0.raw, self.index), &words) }
            }
        }
    };
}
crate::for_each_arity!(specialized_function);
