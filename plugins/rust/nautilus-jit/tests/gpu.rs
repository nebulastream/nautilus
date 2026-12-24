//! Kernels, on the devices that every machine has.
#![cfg(feature = "gpu")]
use nautilus_jit::gpu::{self, Device, DeviceBuffer};
use nautilus_jit::prelude::*;
use nautilus_jit::{Error, Options};

/// Every host backend with each device.
fn on_every_device(test: impl Fn(&Engine, Device)) {
    for backend in ["asmjit", "tbc", "cpp", "mlir"] {
        for (name, device) in [("cpu", Device::Cpu), ("emulator", Device::Emulator)] {
            let engine = Engine::builder().backend(backend).option("gpu.device", name).build();
            match engine {
                Ok(engine) => {
                    println!("backend: {backend} on {name}");
                    test(&engine, device);
                }
                Err(Error::Unavailable(_)) => {}
                Err(error) => panic!("{error}"),
            }
        }
    }
}

#[test]
fn devices() {
    let mut options = Options::new();
    options.set("gpu.device", "emulator");
    assert_eq!(Device::selected(&options).unwrap(), Device::Emulator);
    assert!(Device::Emulator.is_available());
    let info = Device::Emulator.info().unwrap();
    assert!(!info.name.is_empty() && info.max_threads_per_block > 0, "{info:?}");
}

#[test]
fn loops_over_host_arrays() {
    on_every_device(|engine, _| {
        let saxpy = engine
            .compile_fn(|a: Val<f32>, x: Slice<f32>, y: SliceMut<f32>| {
                let body = |i: Val<usize>, a: Val<f32>, x: ConstPtr<f32>, y: Ptr<f32>| {
                    let i = i.cast::<isize>();
                    // SAFETY: the arrays have as many elements, and each thread its own
                    unsafe { y.at(i).store(a * x.at(i).load() + y.at(i).load()) }
                };
                gpu::parallel_for("saxpy", y.len(), body, (a, gpu::copy_in(x), gpu::copy_in_out(y)));
            })
            .unwrap();
        for n in [0, 1, 256, 1000] {
            let x: Vec<f32> = (0..n).map(|i| i as f32).collect();
            let mut y = vec![1.0; n];
            saxpy.call(2.0, &x, &mut y).unwrap();
            assert!(y.iter().zip(&x).all(|(y, x)| *y == 2.0 * x + 1.0));
        }
        // the index has the type of the count, and a negative count is none
        let fill = engine
            .compile_fn(|out: SliceMut<i32>, n: Val<i32>| {
                let body = |i: Val<i32>, out: Ptr<i32>| unsafe { out.at(i.cast::<isize>()).store(-i) };
                gpu::parallel_for("fill", n, body, (gpu::copy_in_out(out),));
                // the same name again
                gpu::parallel_for("fill", n, body, (gpu::copy_in_out(out),));
            })
            .unwrap();
        let mut out = [7; 300];
        fill.call(&mut out, -5).unwrap();
        assert_eq!(out, [7; 300]);
        fill.call(&mut out, 299).unwrap();
        assert!((0..299).all(|i| out[i] == -(i as i32)) && out[299] == 7);
        let plane = engine
            .compile_fn(|out: SliceMut<u32>, width: Val<u32>, height: Val<u32>| {
                let body = |(x, y): (Val<u32>, Val<u32>), width: Val<u32>, out: Ptr<u32>| unsafe {
                    out.at((y * width + x).cast::<isize>()).store(x * 1000 + y);
                };
                // SAFETY: the loop writes all of it
                let out = unsafe { gpu::copy_out(out) };
                gpu::parallel_for_2d("plane", (width, height), body, (width, out));
            })
            .unwrap();
        let mut out = [0; 20 * 35];
        plane.call(&mut out, 20, 35).unwrap();
        assert!((0..out.len() as u32).all(|i| out[i as usize] == i % 20 * 1000 + i / 20));
    });
}

#[test]
fn reductions() {
    on_every_device(|engine, _| {
        let f = engine
            .compile_fn(|x: Slice<i32>, what: Val<i32>| {
                let x_in = gpu::copy_in(x);
                let element = |i: Val<usize>, x: ConstPtr<i32>| unsafe { x.at(i.cast::<isize>()).load() };
                let wide = move |i: Val<usize>, x: ConstPtr<i32>| element(i, x).cast::<i64>();
                let result = Var::new(0i64);
                if_(what.eq(0), || {
                    result.set(gpu::parallel_reduce("sum", x.len(), gpu::Sum, wide, (x_in,)));
                });
                if_(what.eq(1), || {
                    result.set(gpu::parallel_reduce("min", x.len(), gpu::Min, element, (x_in,)).cast::<i64>());
                });
                if_(what.eq(2), || {
                    result.set(gpu::parallel_reduce("max", x.len(), gpu::Max, element, (x_in,)).cast::<i64>());
                });
                result.get()
            })
            .unwrap();
        // more than 1024 blocks of 256 in the last one
        for n in [0, 1, 257, 5000, 300_000] {
            let x: Vec<i32> = (0..n).map(|i| (i % 1000 * 7919 % 10_007) - 5000).collect();
            assert_eq!(
                f.call(&x, 0).unwrap(),
                x.iter().map(|&x| i64::from(x)).sum::<i64>(),
                "{n}"
            );
            assert_eq!(
                f.call(&x, 1).unwrap(),
                x.iter().copied().min().unwrap_or(i32::MAX).into()
            );
            assert_eq!(
                f.call(&x, 2).unwrap(),
                x.iter().copied().max().unwrap_or(i32::MIN).into()
            );
        }
    });
}

#[test]
fn a_kernel_and_the_memory_of_the_device() {
    // barriers and shared memory need more than one thread of a block, which the device `cpu` has not
    on_every_device(|engine, device| {
        let mut module = Module::new();
        let kernel = module
            .function("reverse", |data: Ptr<i32>, count: Ptr<u32>| {
                let ([thread, ..], [size, ..], [block, ..]) =
                    (gpu::thread_index(), gpu::block_size(), gpu::block_index());
                let at = |i: Val<u32>| (block * size + i).cast::<isize>();
                let shared = gpu::shared_array::<i32>(16);
                // SAFETY: the launch passes an array for the grid, and a counter
                unsafe {
                    shared.at(thread.cast::<isize>()).store(data.at(at(thread)).load());
                    gpu::sync_threads();
                    data.at(at(thread))
                        .store(shared.at((size - 1 - thread).cast::<isize>()).load());
                    let _ = gpu::atomic_add(count, 1);
                }
            })
            .unwrap();
        let host = module
            .function("host", move |data: Ptr<i32>, count: Ptr<u32>, blocks: Val<u32>| {
                // SAFETY: the callers pass memory of the device
                unsafe { kernel.launch_async(blocks, 16, (data, count)) };
                gpu::synchronize();
            })
            .unwrap();
        let host = engine.compile(&module).unwrap().function(&host);
        let values: Vec<i32> = (0..64).collect();
        let mut data = DeviceBuffer::new(device, &values).unwrap();
        let mut count = DeviceBuffer::new(device, &[0u32]).unwrap();
        // SAFETY: 4 blocks of 16 elements
        unsafe { host.call_unchecked(data.as_mut_ptr(), count.as_mut_ptr(), 4) }.unwrap();
        gpu::wait().unwrap();
        assert_eq!(count.to_vec().unwrap(), [64]);
        assert!((0..64).all(|i| data.to_vec().unwrap()[i] == (i / 16 * 16 + 15 - i % 16) as i32));

        assert_eq!((data.len(), data.is_empty()), (64, false));
        data.write(62, &[5, 6]).unwrap();
        let mut last = [0; 3];
        data.read(61, &mut last).unwrap();
        assert_eq!(last[1..], [5, 6]);
        assert!(matches!(data.write(63, &[5, 6]), Err(Error::Invalid(_))));
        assert!(matches!(data.read(usize::MAX, &mut last), Err(Error::Invalid(_))));
    });
}

#[test]
fn what_a_body_cannot_do() {
    let engine = Engine::builder().option("gpu.device", "cpu").build().unwrap();
    // it uses a value of the host function
    let error = engine.compile_fn(|out: SliceMut<i32>, x: Val<i32>| {
        let body = move |i: Val<usize>, out: Ptr<i32>| unsafe { out.at(i.cast::<isize>()).store(x) };
        gpu::parallel_for("captures", out.len(), body, (gpu::copy_in_out(out),));
    });
    let Err(Error::Build { message, .. }) = &error else {
        panic!("{error:?}")
    };
    assert!(
        message.contains("kernel `captures`") && message.contains("gpu.rs"),
        "{message}"
    );
}
