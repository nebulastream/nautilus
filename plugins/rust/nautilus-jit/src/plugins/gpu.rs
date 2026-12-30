//! The plugin `gpu`: kernels on NVIDIA and Apple GPUs, and on the CPU for tests.
//!
//! The option `gpu.device` of the engine selects the device.
//!
//! ```no_run
//! # use nautilus_jit::prelude::*;
//! use nautilus_jit::gpu;
//!
//! # fn main() -> nautilus_jit::Result<()> {
//! let engine = Engine::builder().option("gpu.device", "auto").build()?;
//! let saxpy = engine.compile_fn(|a: Val<f32>, x: Slice<f32>, y: SliceMut<f32>| {
//!     let body = |i: Val<usize>, a: Val<f32>, x: ConstPtr<f32>, y: Ptr<f32>| {
//!         let i = i.cast::<isize>();
//!         // SAFETY: both arrays are as long as `y`, and no two threads have the same `i`
//!         unsafe { y.at(i).store(a * x.at(i).load() + y.at(i).load()) }
//!     };
//!     gpu::parallel_for("saxpy", y.len(), body, (a, gpu::copy_in(x), gpu::copy_in_out(y)));
//! })?;
//! let mut y = [1.0; 1000];
//! saxpy.call(2.0, &[3.0; 1000], &mut y)?;
//! # Ok(())
//! # }
//! ```
//!
//! What a kernel can do is less than what other compiled functions can: it calls no Rust functions, so that it has no
//! slices, whose checks would.
use super::{raw_intrinsic, scalar_intrinsic};
use crate::context::{build, current, current_module, reject, status, value};
use crate::control_flow::{for_, for_step, if_};
use crate::engine::Options;
use crate::error::{check, last_error, string_ref, text, Result};
use crate::function::FunctionRef;
use crate::ptr::Ptr;
use crate::slice::{Slice, SliceMut};
use crate::sys;
use crate::types::{next_parameter, operand, Castable, Integer, IntoVal, Number, Scalar};
use crate::val::{select, Val, Var};
use std::fmt;
use std::marker::PhantomData;

// ---- device code ---------------------------------------------------------------------------------------------------

macro_rules! positions {
    ($($(#[$doc:meta])* $name:ident $x:literal $y:literal $z:literal;)*) => {$(
        $(#[$doc])*
        #[track_caller]
        pub fn $name() -> [Val<u32>; 3] {
            [scalar_intrinsic($x, &[]), scalar_intrinsic($y, &[]), scalar_intrinsic($z, &[])]
        }
    )*};
}
positions! {
    /// The place of the running thread in its block: x, y and z.
    thread_index "gpu.thread_idx_x" "gpu.thread_idx_y" "gpu.thread_idx_z";
    /// The place of its block in the grid.
    block_index "gpu.block_idx_x" "gpu.block_idx_y" "gpu.block_idx_z";
    /// The threads of a block.
    block_size "gpu.block_dim_x" "gpu.block_dim_y" "gpu.block_dim_z";
    /// The blocks of the grid.
    grid_size "gpu.grid_dim_x" "gpu.grid_dim_y" "gpu.grid_dim_z";
}

/// The place of the running thread in its warp (SIMD group).
#[track_caller]
pub fn lane_index() -> Val<u32> {
    scalar_intrinsic("gpu.lane_idx", &[])
}
/// The threads of a warp.
#[track_caller]
pub fn warp_size() -> Val<u32> {
    scalar_intrinsic("gpu.warp_size", &[])
}
/// Waits for the other threads of the block.
#[track_caller]
pub fn sync_threads() {
    raw_intrinsic("gpu.sync_threads", &[]);
}
/// Memory that the threads of a block share, uninitialized: `length` elements, a constant of the kernel.
#[track_caller]
pub fn shared_array<T: 'static>(length: usize) -> Ptr<T> {
    let bytes = size_of::<T>()
        .checked_mul(length)
        .and_then(|bytes| u32::try_from(bytes).ok());
    if bytes.is_none() {
        reject("shared memory of 4 GiB or more");
    }
    let arguments: [u32; 3] = [bytes.unwrap_or(1), align_of::<T>() as u32, u32::MAX];
    scalar_intrinsic("gpu.shared_alloca", &arguments.map(|x| operand::<u32>(x)))
}

/// A number that the threads of a device can change at once.
pub trait Atomic: Castable + Number {
    #[doc(hidden)]
    const NAME: &'static str;
}
macro_rules! atomic {
    ($($type:ident $name:literal;)*) => { $(impl Atomic for $type { const NAME: &'static str = $name; })* };
}
atomic! { i32 "i32"; u32 "u32"; i64 "i64"; isize "i64"; u64 "u64"; usize "u64"; f32 "f32"; }

macro_rules! atomic_functions {
    ($($(#[$doc:meta])* $name:ident $operation:literal $($bound:ident)?;)*) => {$(
        $(#[$doc])*
        ///
        /// # Safety
        /// Whenever the compiled code gets here, the pointer is valid for reading and writing an aligned `T`, and
        /// other threads access it with these functions only.
        #[track_caller]
        pub unsafe fn $name<T: Atomic $(+ $bound)?>(target: Ptr<T>, operand: impl IntoVal<T>) -> Val<T> {
            let name = format!(concat!("gpu.atomic_", $operation, "_{}"), T::NAME);
            scalar_intrinsic(&name, &[target.raw(), crate::types::operand(operand)])
        }
    )*};
}
atomic_functions! {
    /// Adds, and returns the old value.
    atomic_add "add";
    /// Subtracts, and returns the old value.
    atomic_sub "sub" Integer;
    /// Writes the smaller of the two, and returns the old value.
    atomic_min "min" Integer;
    /// Writes the larger of the two, and returns the old value.
    atomic_max "max" Integer;
    /// The bitwise and; returns the old value.
    atomic_and "and" Integer;
    /// The bitwise or; returns the old value.
    atomic_or "or" Integer;
    /// The bitwise exclusive or; returns the old value.
    atomic_xor "xor" Integer;
    /// Writes the value, and returns the old one.
    atomic_swap "xchg" Integer;
}
/// Writes `new` if the value is `expected`, and returns the old value.
///
/// # Safety
/// As for [`atomic_add`].
#[track_caller]
pub unsafe fn atomic_compare_exchange<T: Atomic + Integer>(
    target: Ptr<T>,
    expected: impl IntoVal<T>,
    new: impl IntoVal<T>,
) -> Val<T> {
    let name = format!("gpu.atomic_cas_{}", T::NAME);
    scalar_intrinsic(&name, &[target.raw(), operand(expected), operand(new)])
}

/// The value that the thread at `lane` of the warp has.
#[track_caller]
pub fn warp_shuffle<T: Atomic>(x: impl IntoVal<T>, lane: impl IntoVal<u32>) -> Val<T> {
    let name = format!("gpu.warp_shuffle_{}", T::NAME);
    scalar_intrinsic(&name, &[operand(x), operand(lane)])
}
/// The value that the thread has whose lane differs in the bits of `mask`.
#[track_caller]
pub fn warp_shuffle_xor<T: Atomic>(x: impl IntoVal<T>, mask: impl IntoVal<u32>) -> Val<T> {
    let name = format!("gpu.warp_shuffle_xor_{}", T::NAME);
    scalar_intrinsic(&name, &[operand(x), operand(mask)])
}
/// Whether the condition is true for any thread of the warp.
#[track_caller]
pub fn warp_any(condition: impl IntoVal<bool>) -> Val<bool> {
    scalar_intrinsic("gpu.warp_any", &[operand(condition)])
}
/// Whether the condition is true for all threads of the warp.
#[track_caller]
pub fn warp_all(condition: impl IntoVal<bool>) -> Val<bool> {
    scalar_intrinsic("gpu.warp_all", &[operand(condition)])
}
/// A bit for each thread of the warp that says whether its condition is true.
#[track_caller]
pub fn warp_ballot(condition: impl IntoVal<bool>) -> Val<u64> {
    scalar_intrinsic("gpu.warp_ballot", &[operand(condition)])
}

// ---- launches ------------------------------------------------------------------------------------------------------

/// A size of up to three dimensions: a number, or a tuple of two or three.
pub trait Size {
    #[doc(hidden)]
    fn values(self) -> [sys::NautilusValue; 3];
}
impl<T: IntoVal<u32>> Size for T {
    #[track_caller]
    fn values(self) -> [sys::NautilusValue; 3] {
        [operand(self), operand(1u32), operand(1u32)]
    }
}
impl<X: IntoVal<u32>, Y: IntoVal<u32>> Size for (X, Y) {
    #[track_caller]
    fn values(self) -> [sys::NautilusValue; 3] {
        [operand(self.0), operand(self.1), operand(1u32)]
    }
}
impl<X: IntoVal<u32>, Y: IntoVal<u32>, Z: IntoVal<u32>> Size for (X, Y, Z) {
    #[track_caller]
    fn values(self) -> [sys::NautilusValue; 3] {
        [operand(self.0), operand(self.1), operand(self.2)]
    }
}

/// An array of the host as an argument of one launch, which copies it.
#[derive(Debug)]
pub struct HostArray<P> {
    pointer: Val<P>,
    bytes: Val<u64>,
    way: u32,
}
impl<P> Clone for HostArray<P> {
    fn clone(&self) -> Self {
        *self
    }
}
impl<P> Copy for HostArray<P> {}

#[track_caller]
fn bytes<T>(length: Val<usize>) -> Val<u64> {
    length.cast::<u64>() * size_of::<T>() as u64
}
/// An array that the kernel only reads.
#[track_caller]
pub fn copy_in<T: 'static>(array: Slice<T>) -> HostArray<*const T> {
    HostArray {
        pointer: array.as_ptr(),
        bytes: bytes::<T>(array.len()),
        way: 1,
    }
}
/// An array of which the kernel writes every element. It is not copied to the device: what the kernel does not write is
/// undefined afterwards.
///
/// # Safety
/// The kernel does write every element.
#[track_caller]
pub unsafe fn copy_out<T: 'static>(array: SliceMut<T>) -> HostArray<*mut T> {
    HostArray {
        pointer: array.as_mut_ptr(),
        bytes: bytes::<T>(array.len()),
        way: 2,
    }
}
/// An array that the kernel reads and writes, or writes in part.
#[track_caller]
pub fn copy_in_out<T: 'static>(array: SliceMut<T>) -> HostArray<*mut T> {
    HostArray {
        pointer: array.as_mut_ptr(),
        bytes: bytes::<T>(array.len()),
        way: 3,
    }
}

/// The traits of arguments and parameters are sealed: a launch passes the arguments as untyped memory, and the kernel
/// takes from it what the parameters say.
mod sealed {
    pub trait Sealed {}
}
use sealed::Sealed;
impl<T: Scalar> Sealed for T {}
impl<T: Scalar> Sealed for Val<T> {}
impl<T: Scalar> Sealed for Var<T> {}
impl<P: Scalar> Sealed for HostArray<P> {}

/// An argument for the parameter `T` of a kernel: something that is [`IntoVal`], or a [`HostArray`].
pub trait KernelArgument: Sealed {
    /// The type of the parameter.
    type Parameter: Scalar;
    /// Declares an array to the launch that follows.
    #[doc(hidden)]
    fn value(self) -> sys::NautilusValue;
}
impl<T: Scalar> KernelArgument for T {
    type Parameter = T;
    #[track_caller]
    fn value(self) -> sys::NautilusValue {
        operand(self)
    }
}
impl<T: Scalar> KernelArgument for Val<T> {
    type Parameter = T;
    fn value(self) -> sys::NautilusValue {
        self.raw()
    }
}
impl<T: Scalar> KernelArgument for Var<T> {
    type Parameter = T;
    #[track_caller]
    fn value(self) -> sys::NautilusValue {
        self.get().raw()
    }
}
impl<P: Scalar> KernelArgument for HostArray<P> {
    type Parameter = P;
    #[track_caller]
    fn value(self) -> sys::NautilusValue {
        raw_intrinsic(
            "gpu.host_buffer",
            &[self.pointer.raw(), self.bytes.raw(), operand(self.way)],
        );
        self.pointer.raw()
    }
}

/// The arguments of a launch: a tuple of [`KernelArgument`]s.
pub trait KernelArguments: Sealed {
    /// The parameters of the kernel, as a tuple.
    type Parameters: KernelParameters;
    #[doc(hidden)]
    fn values(self) -> Vec<sys::NautilusValue>;
}
/// The types of the parameters of a kernel.
pub trait KernelParameters: Sealed {
    #[doc(hidden)]
    type Staged: Copy;
    #[doc(hidden)]
    fn types() -> Vec<sys::NautilusType>;
    #[doc(hidden)]
    fn next(index: &mut u32) -> Self::Staged;
}
/// The body of a parallel loop: a function of the index and the arguments. It is built as a kernel, so it cannot use the
/// values of the function around it, which exist on the host only: they are passed as arguments.
#[diagnostic::on_unimplemented(
    message = "`{Self}` is not the body of a parallel loop",
    note = "it takes the index and then the arguments that are passed behind the body, each a `Val<_>`"
)]
pub trait LoopBody<Index, Parameters: KernelParameters> {
    /// What it returns: nothing, or the values of a reduction.
    type Output;
    #[doc(hidden)]
    fn run(&self, index: Index, parameters: Parameters::Staged) -> Self::Output;
}

/// Stores the arguments where the launch finds them: 8 bytes for each, a narrow one in the low ones.
#[track_caller]
fn launch_raw(
    name: &str,
    kernel: sys::NautilusValue,
    grid: impl Size,
    block: impl Size,
    values: &[sys::NautilusValue],
) {
    let slots = crate::ptr::stack_array::<u64>(values.len());
    for (i, value) in values.iter().enumerate() {
        let slot = slots.at(i as isize).raw();
        // SAFETY: the function is being built, and the slot is ours
        status(unsafe { sys::nautilus_build_store(current(), slot, *value) });
    }
    let mut arguments = vec![kernel, operand(std::ptr::null::<()>())];
    arguments.extend(grid.values());
    arguments.extend(block.values());
    arguments.extend([slots.raw(), operand(values.len() as u32)]);
    raw_intrinsic(name, &arguments);
}

macro_rules! kernels {
    ($($name:ident $x:ident $argument:ident),*) => {
        impl<$($name),*> Sealed for ($($name,)*) {}
        impl<$($name: KernelArgument),*> KernelArguments for ($($name,)*) {
            type Parameters = ($($name::Parameter,)*);
            #[track_caller]
            fn values(self) -> Vec<sys::NautilusValue> {
                let ($($x,)*) = self;
                vec![$($x.value()),*]
            }
        }
        impl<$($name: Scalar),*> KernelParameters for ($($name,)*) {
            type Staged = ($(Val<$name>,)*);
            fn types() -> Vec<sys::NautilusType> {
                vec![$(<$name as Scalar>::TYPE),*]
            }
            #[allow(unused_variables, clippy::unused_unit)]
            fn next(index: &mut u32) -> Self::Staged {
                ($(next_parameter::<$name>(index),)*)
            }
        }
        impl<Index, R, Body, $($name: Scalar),*> LoopBody<Index, ($($name,)*)> for Body
        where
            Body: Fn(Index, $(Val<$name>),*) -> R,
        {
            type Output = R;
            #[track_caller]
            fn run(&self, index: Index, ($($x,)*): ($(Val<$name>,)*)) -> R {
                self(index, $($x),*)
            }
        }
        impl<$($name: Scalar),*> FunctionRef<fn($($name),*)> {
            /// Runs the function as a kernel, once for each thread of `grid` blocks with `block` threads, and waits for the
            /// end. The arguments are a tuple of [`KernelArgument`]s. If the device cannot run it, the compiled function
            /// that launches throws.
            ///
            /// # Safety
            /// What the pointers point to is memory of the device, or a [`HostArray`]. The kernel accesses it as
            /// it may, in every thread of this grid, and without two threads that access the same memory at once if one of
            /// them writes.
            #[track_caller]
            pub unsafe fn launch<Arguments>(self, grid: impl Size, block: impl Size, arguments: Arguments)
            where
                Arguments: KernelArguments<Parameters = ($($name,)*)>,
            {
                launch_raw("gpu.launch", self.address().raw(), grid, block, &arguments.values());
            }
            /// [`launch`](Self::launch) that does not wait. The launches of a thread run in order, and [`synchronize`]
            /// or [`wait`] wait for them and report their errors.
            ///
            /// # Safety
            /// As for [`launch`](Self::launch), until the kernel has ended.
            #[track_caller]
            pub unsafe fn launch_async<Arguments>(self, grid: impl Size, block: impl Size, arguments: Arguments)
            where
                Arguments: KernelArguments<Parameters = ($($name,)*)>,
            {
                launch_raw("gpu.launch_async", self.address().raw(), grid, block, &arguments.values());
            }
        }
    };
}
crate::for_each_arity!(kernels);

/// Waits in compiled code for every launch that did not. If one failed, the function throws.
#[track_caller]
pub fn synchronize() {
    raw_intrinsic("gpu.synchronize", &[]);
}
/// Waits on the host for every launch of this thread that did not wait, and returns the error of one that failed.
pub fn wait() -> Result<()> {
    // SAFETY: it takes no arguments
    check(unsafe { sys::nautilus_gpu_wait() })
}

/// Builds a kernel in the module of the function that is being built.
#[track_caller]
fn kernel(name: &str, types: &[sys::NautilusType], body: impl FnOnce(&mut u32)) -> sys::NautilusValue {
    let module = current_module();
    let add = |name: &str| unsafe {
        // SAFETY: the module is alive while its function is being built
        sys::nautilus_module_add_function(
            module.raw,
            string_ref(name),
            sys::NAUTILUS_TYPE_VOID as i32,
            types.as_ptr(),
            types.len(),
            sys::NAUTILUS_LINKAGE_INTERNAL as i32,
        )
    };
    // two loops may have the same name
    let names = std::iter::once(name.to_owned()).chain((2..1000).map(|i| format!("{name}_{i}")));
    let function = names.map(|name| add(&name)).find(|function| !function.is_null());
    let Some(function) = function else {
        reject(format!("cannot add the kernel `{name}`: {}", last_error()));
        return sys::NautilusValue { id: 0, function: 0 };
    };
    let built = build(function, module, || {
        body(&mut 0);
        // SAFETY: the kernel is being built
        status(unsafe { sys::nautilus_build_return_void(current()) });
    });
    let finished = check(unsafe { sys::nautilus_function_finish(function) });
    if let Some(message) = built.error.or(finished.err().map(|error| error.to_string())) {
        let place = built.failed_at.map(|at| format!(" (at {at})")).unwrap_or_default();
        reject(format!("in the kernel `{name}`: {message}{place}"));
    }
    // SAFETY: both functions are of the module that is being built
    value(unsafe { sys::nautilus_build_function_address(current(), function) })
}

const LOOP_BLOCK: u32 = 256;
const LOOP_TILE: u32 = 16;

/// The blocks of `size` threads for `count` elements. `count + size` could overflow.
#[track_caller]
fn blocks_for<C: Integer + Castable>(count: Val<C>, size: u32) -> Val<u32> {
    let size = Val::from(size).cast::<C>();
    let zero = Val::from(0u32).cast::<C>();
    (count / size).cast::<u32>() + (count % size).ne(zero).cast::<u32>()
}
/// The number of elements without a sign: a negative one is an empty loop.
#[track_caller]
fn element_count<I: Integer + Castable, C: Castable>(count: Val<I>) -> Val<C> {
    let zero = Val::from(0u8).cast::<I>();
    let count = if I::SIGNED {
        select(count.lt(zero), zero, count)
    } else {
        count
    };
    count.cast()
}

#[track_caller]
fn loop_of<Index, Count, Arguments, Body>(launch: &str, name: &str, count: Val<Count>, body: Body, arguments: Arguments)
where
    Index: Integer + Castable,
    Count: Integer + Castable,
    Arguments: KernelArguments,
    Body: LoopBody<Val<Index>, Arguments::Parameters, Output = ()>,
{
    let mut types = vec![Count::TYPE];
    types.extend(Arguments::Parameters::types());
    let kernel = kernel(name, &types, |next| {
        let count = next_parameter::<Count>(next);
        let parameters = Arguments::Parameters::next(next);
        let ([block, ..], [size, ..], [thread, ..]) = (block_index(), block_size(), thread_index());
        let i = block.cast::<Count>() * size.cast::<Count>() + thread.cast::<Count>();
        if_(i.lt(count), || body.run(i.cast(), parameters));
    });
    let blocks = blocks_for(count, LOOP_BLOCK);
    let mut values = vec![count.raw()];
    values.extend(arguments.values());
    launch_raw(launch, kernel, blocks, LOOP_BLOCK, &values);
}

#[track_caller]
fn sized_loop<Index, Arguments, Body>(launch: &str, name: &str, n: Val<Index>, body: Body, arguments: Arguments)
where
    Index: Integer + Castable,
    Arguments: KernelArguments,
    Body: LoopBody<Val<Index>, Arguments::Parameters, Output = ()>,
{
    // 64-bit numbers cost more on a device
    if size_of::<Index>() <= 4 {
        loop_of::<Index, u32, _, _>(launch, name, element_count(n), body, arguments);
    } else {
        loop_of::<Index, u64, _, _>(launch, name, element_count(n), body, arguments);
    }
}

/// Runs `body(i, …arguments)` for every `i` below `n` on the device, in any order and at the same time, and waits for the
/// end. `name` is that of the kernel in errors and profilers.
///
/// The body is a closure whose parameters have their types written out: the index, with the type of `n`, and one for each
/// of the `arguments`, a tuple of [`KernelArgument`]s. It accesses memory through raw pointers, so that its `unsafe`
/// blocks promise that the threads do not disturb each other.
#[track_caller]
pub fn parallel_for<Index, Arguments, Body>(name: &str, n: impl IntoVal<Index>, body: Body, arguments: Arguments)
where
    Index: Integer + Castable,
    Arguments: KernelArguments,
    Body: LoopBody<Val<Index>, Arguments::Parameters, Output = ()>,
{
    sized_loop("gpu.launch", name, n.into_val(), body, arguments);
}
/// [`parallel_for`] that does not wait; see [`synchronize`].
///
/// # Safety
/// Nobody else accesses the memory that the body uses until the loop has ended.
#[track_caller]
pub unsafe fn parallel_for_async<Index, Arguments, Body>(
    name: &str,
    n: impl IntoVal<Index>,
    body: Body,
    arguments: Arguments,
) where
    Index: Integer + Castable,
    Arguments: KernelArguments,
    Body: LoopBody<Val<Index>, Arguments::Parameters, Output = ()>,
{
    sized_loop("gpu.launch_async", name, n.into_val(), body, arguments);
}

/// [`parallel_for`] in two dimensions: `body((x, y), …arguments)` for `x` below `width` and `y` below `height`.
#[track_caller]
pub fn parallel_for_2d<Arguments, Body>(
    name: &str,
    (width, height): (impl IntoVal<u32>, impl IntoVal<u32>),
    body: Body,
    arguments: Arguments,
) where
    Arguments: KernelArguments,
    Body: LoopBody<(Val<u32>, Val<u32>), Arguments::Parameters, Output = ()>,
{
    let mut types = vec![<u32 as Scalar>::TYPE; 2];
    types.extend(Arguments::Parameters::types());
    let kernel = kernel(name, &types, |next| {
        let (width, height) = (next_parameter::<u32>(next), next_parameter::<u32>(next));
        let parameters = Arguments::Parameters::next(next);
        let (block, size, thread) = (block_index(), block_size(), thread_index());
        let [x, y] = [0, 1].map(|i| block[i] * size[i] + thread[i]);
        if_(x.lt(width) & y.lt(height), || body.run((x, y), parameters));
    });
    let (width, height) = (width.into_val(), height.into_val());
    let grid = (blocks_for(width, LOOP_TILE), blocks_for(height, LOOP_TILE));
    let mut values = vec![width.raw(), height.raw()];
    values.extend(arguments.values());
    launch_raw("gpu.launch", kernel, grid, (LOOP_TILE, LOOP_TILE), &values);
}

/// How a reduction combines two values. An operation of your own is associative and commutative.
pub trait Reduction<T: Scalar> {
    /// The value that changes no other one.
    fn identity(&self) -> T;
    /// Combines two values, on the device and on the host.
    fn combine(&self, a: Val<T>, b: Val<T>) -> Val<T>;
}
/// The sum.
#[derive(Clone, Copy, Debug)]
pub struct Sum;
/// The product.
#[derive(Clone, Copy, Debug)]
pub struct Product;
/// The smallest value.
#[derive(Clone, Copy, Debug)]
pub struct Min;
/// The largest value.
#[derive(Clone, Copy, Debug)]
pub struct Max;
macro_rules! reductions {
    ($($type:ident $low:expr, $high:expr;)*) => {$(
        reductions!(@ $type Sum 0 as $type, |a, b| a + b);
        reductions!(@ $type Product 1 as $type, |a, b| a * b);
        reductions!(@ $type Min $high, |a, b| a.min(b));
        reductions!(@ $type Max $low, |a, b| a.max(b));
    )*};
    (@ $type:ident $name:ident $identity:expr, |$a:ident, $b:ident| $combine:expr) => {
        impl Reduction<$type> for $name {
            fn identity(&self) -> $type {
                $identity
            }
            #[track_caller]
            fn combine(&self, $a: Val<$type>, $b: Val<$type>) -> Val<$type> {
                $combine
            }
        }
    };
}
reductions! {
    i8 i8::MIN, i8::MAX; i16 i16::MIN, i16::MAX; i32 i32::MIN, i32::MAX; i64 i64::MIN, i64::MAX;
    u8 0, u8::MAX; u16 0, u16::MAX; u32 0, u32::MAX; u64 0, u64::MAX;
    isize isize::MIN, isize::MAX; usize 0, usize::MAX;
    f32 f32::NEG_INFINITY, f32::INFINITY; f64 f64::NEG_INFINITY, f64::INFINITY;
}

/// Combines `body(i, …arguments)` for every `i` below `n` with `reduction` ([`Sum`], [`Product`], [`Min`], [`Max`]), and
/// returns the result to the host. It has the type that the body returns: convert there what could overflow. The order
/// depends on `n` alone, so that a sum of floats is the same every time.
#[track_caller]
pub fn parallel_reduce<Index, T, Arguments, Body>(
    name: &str,
    n: impl IntoVal<Index>,
    reduction: impl Reduction<T>,
    body: Body,
    arguments: Arguments,
) -> Val<T>
where
    Index: Integer + Castable,
    T: Number,
    Arguments: KernelArguments,
    Body: LoopBody<Val<Index>, Arguments::Parameters, Output = Val<T>>,
{
    /// The most blocks: enough for the largest devices, few enough for the host. The library has room for as many results.
    const MAX_BLOCKS: u32 = 1024;
    /// Two rounds of 16 instead of eight of 2: a barrier costs more than a few reads.
    const ROOTS: u32 = 16;

    let mut types = vec![<u64 as Scalar>::TYPE, <u64 as Scalar>::TYPE, <*mut T as Scalar>::TYPE];
    types.extend(Arguments::Parameters::types());
    let kernel = kernel(name, &types, |next| {
        let (count, per_block) = (next_parameter::<u64>(next), next_parameter::<u64>(next));
        let results = next_parameter::<*mut T>(next);
        let parameters = Arguments::Parameters::next(next);
        let shared = shared_array::<T>(LOOP_BLOCK as usize);
        let shared = |i: Val<u32>| shared.at(i.cast::<isize>());
        let ([thread, ..], [block, ..]) = (thread_index(), block_index());
        let begin = block.cast::<u64>() * per_block;
        let end = count.min(begin + per_block);
        let result = Var::new(reduction.identity());
        // neighbors of a warp read neighbors
        for_step(begin + thread.cast::<u64>(), end, u64::from(LOOP_BLOCK), |i| {
            result.set(reduction.combine(result.get(), body.run(i.cast(), parameters)));
        });
        // SAFETY: each thread writes its own element, and reads those of others behind a barrier
        unsafe {
            let gather = |begin: Val<u32>, end: u32, step: u32| {
                for_step(begin, end, step, |i| {
                    result.set(reduction.combine(result.get(), shared(i).load()));
                });
            };
            shared(thread).store(result);
            sync_threads();
            if_(thread.lt(ROOTS), || {
                gather(thread + ROOTS, LOOP_BLOCK, ROOTS);
                shared(thread).store(result);
            });
            sync_threads();
            if_(thread.eq(0), || {
                gather(Val::from(1), ROOTS, 1);
                results.at(block.cast::<isize>()).store(result);
            });
        }
    });

    let count = element_count::<Index, u64>(n.into_val());
    let needed = blocks_for(count, LOOP_BLOCK);
    let blocks = needed.min(MAX_BLOCKS);
    // a multiple of the block, so that every thread has as many elements; there is no block for an empty range
    let divisor = blocks.max(1);
    let per_block = (needed / divisor + (needed % divisor).ne(0).cast::<u32>()).cast::<u64>() * u64::from(LOOP_BLOCK);
    let results: Ptr<T> = scalar_intrinsic("gpu.reduction_slots", &[]);
    let output = HostArray {
        pointer: results,
        bytes: blocks.cast::<u64>() * size_of::<T>() as u64,
        way: 2,
    };
    let mut values = vec![count.raw(), per_block.raw(), output.value()];
    values.extend(arguments.values());
    launch_raw("gpu.launch", kernel, blocks, LOOP_BLOCK, &values);
    let result = Var::new(reduction.identity());
    for_(0, blocks, |i| {
        // SAFETY: every block has written its result
        let one = unsafe { results.at(i.cast::<isize>()).load() };
        result.set(reduction.combine(result.get(), one));
    });
    result.get()
}

// ---- devices and their memory --------------------------------------------------------------------------------------

/// What runs a kernel.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Device {
    /// An NVIDIA GPU.
    Cuda,
    /// An Apple GPU.
    Metal,
    /// The host.
    Cpu,
    /// The host with all that a grid can do, for tests.
    Emulator,
}
/// What is known about a device.
#[derive(Clone, Debug)]
#[non_exhaustive]
pub struct DeviceInfo {
    /// Its name.
    pub name: String,
    /// Its memory in bytes, 0 if unknown.
    pub total_memory: u64,
    /// The most threads of a block.
    pub max_threads_per_block: u32,
    /// The most memory that the threads of a block share, in bytes.
    pub max_shared_bytes: u32,
}
impl Device {
    fn raw(self) -> sys::NautilusGpuDevice {
        (match self {
            Device::Cuda => sys::NAUTILUS_GPU_DEVICE_CUDA,
            Device::Metal => sys::NAUTILUS_GPU_DEVICE_METAL,
            Device::Cpu => sys::NAUTILUS_GPU_DEVICE_CPU,
            Device::Emulator => sys::NAUTILUS_GPU_DEVICE_EMULATOR,
        }) as i32
    }
    /// The device that the option `gpu.device` of an engine with these options selects. Without a GPU, `auto` fails with
    /// [`Error::Unavailable`](crate::Error::Unavailable).
    pub fn selected(options: &Options) -> Result<Self> {
        let mut device = 0;
        // SAFETY: the options are alive
        check(unsafe { sys::nautilus_gpu_device_of(options.raw(), &mut device) })?;
        Ok(match device as u32 {
            sys::NAUTILUS_GPU_DEVICE_CUDA => Device::Cuda,
            sys::NAUTILUS_GPU_DEVICE_METAL => Device::Metal,
            sys::NAUTILUS_GPU_DEVICE_CPU => Device::Cpu,
            _ => Device::Emulator,
        })
    }
    /// Whether kernels can run on it.
    pub fn is_available(self) -> bool {
        // SAFETY: it only takes a number
        unsafe { sys::nautilus_gpu_device_is_available(self.raw()) }
    }
    /// What is known about it.
    pub fn info(self) -> Result<DeviceInfo> {
        // SAFETY: zeros are a valid one, and the name is ours if the call succeeds
        unsafe {
            let mut info: sys::NautilusGpuDeviceInfo = std::mem::zeroed();
            check(sys::nautilus_gpu_device_info(self.raw(), &mut info))?;
            let name = text(sys::NautilusStringRef {
                data: info.name.data,
                length: info.name.length,
            });
            sys::nautilus_string_dispose(info.name);
            Ok(DeviceInfo {
                name,
                total_memory: info.total_memory,
                max_threads_per_block: info.max_threads_per_block,
                max_shared_bytes: info.max_shared_bytes,
            })
        }
    }
}

/// An array of numbers on a device.
pub struct DeviceBuffer<T> {
    raw: sys::NautilusGpuBufferRef,
    length: usize,
    element: PhantomData<T>,
}
// SAFETY: it owns its memory, which is changed through `&mut` or by unsafe code only
unsafe impl<T: Send> Send for DeviceBuffer<T> {}
unsafe impl<T: Sync> Sync for DeviceBuffer<T> {}
impl<T> fmt::Debug for DeviceBuffer<T> {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(f, "DeviceBuffer<{}>({})", std::any::type_name::<T>(), self.length)
    }
}
impl<T> Drop for DeviceBuffer<T> {
    fn drop(&mut self) {
        // SAFETY: it is ours
        unsafe { sys::nautilus_gpu_buffer_dispose(self.raw) };
    }
}
impl<T: Number> DeviceBuffer<T> {
    /// A buffer with a copy of `values`.
    pub fn new(device: Device, values: &[T]) -> Result<Self> {
        // SAFETY: it only takes numbers
        let raw = unsafe { sys::nautilus_gpu_buffer_create(device.raw(), size_of_val(values), false) };
        if raw.is_null() {
            return Err(last_error());
        }
        let mut buffer = DeviceBuffer {
            raw,
            length: values.len(),
            element: PhantomData,
        };
        buffer.write(0, values)?;
        Ok(buffer)
    }
    /// The number of elements.
    pub fn len(&self) -> usize {
        self.length
    }
    /// Whether there is no element.
    pub fn is_empty(&self) -> bool {
        self.length == 0
    }
    /// The address for kernels. The host cannot use it.
    pub fn as_mut_ptr(&mut self) -> *mut T {
        // SAFETY: the buffer is alive, here and below
        unsafe { sys::nautilus_gpu_buffer_data(self.raw).cast() }
    }
    /// The address for kernels that only read. The host cannot use it.
    pub fn as_ptr(&self) -> *const T {
        unsafe { sys::nautilus_gpu_buffer_data(self.raw).cast_const().cast() }
    }
    /// Copies `values` to the elements from `index` on, after the launches of this thread. Fails if there are not as many.
    pub fn write(&mut self, index: usize, values: &[T]) -> Result<()> {
        let (offset, bytes) = (index.saturating_mul(size_of::<T>()), size_of_val(values));
        check(unsafe { sys::nautilus_gpu_buffer_write(self.raw, offset, values.as_ptr().cast(), bytes) })
    }
    /// Copies the elements from `index` on to `values`, after the launches of this thread. Fails if there are not as many.
    pub fn read(&self, index: usize, values: &mut [T]) -> Result<()> {
        let (offset, bytes) = (index.saturating_mul(size_of::<T>()), size_of_val(values));
        check(unsafe { sys::nautilus_gpu_buffer_read(self.raw, offset, values.as_mut_ptr().cast(), bytes) })
    }
    /// A copy of all elements.
    pub fn to_vec(&self) -> Result<Vec<T>> {
        // SAFETY: a number can be zero
        let mut values = vec![unsafe { std::mem::zeroed() }; self.length];
        self.read(0, &mut values)?;
        Ok(values)
    }
}
