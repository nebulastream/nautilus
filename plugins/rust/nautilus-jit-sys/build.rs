//! Finds libnautilus-c: in `NAUTILUS_C_LIBRARY_DIR`, else, with the feature `bundled`, by building it, else where the
//! linker looks for libraries.
use std::path::{Path, PathBuf};
use std::{env, fs};

/// The plugins with C functions of their own, and one of these functions.
const PLUGINS: [(&str, &str); 6] = [
    ("simd", "nautilus_simd_vector_bytes"),
    ("specialization", "nautilus_specialized_create"),
    ("gpu", "nautilus_gpu_device_is_available"),
    ("profiling", "nautilus_counters_create"),
    ("cache", "nautilus_engine_create_cached"),
    ("aot", "nautilus_executable_emit_object"),
];

fn main() {
    println!("cargo:rerun-if-env-changed=NAUTILUS_C_LIBRARY_DIR");
    println!("cargo:rerun-if-changed=build.rs");
    if env::var_os("DOCS_RS").is_some() {
        return;
    }
    let directory = env::var_os("NAUTILUS_C_LIBRARY_DIR")
        .map(PathBuf::from)
        .or_else(bundled);
    if let Some(directory) = &directory {
        println!("cargo:rustc-link-search=native={}", directory.display());
        println!("cargo:libdir={}", directory.display());
        check_plugins(directory);
    } else {
        println!(
            "cargo:warning=NAUTILUS_C_LIBRARY_DIR is not set: libnautilus-c has to be where the linker finds it. \
             The feature `bundled` builds it."
        );
    }
    println!("cargo:rustc-link-lib=dylib=nautilus-c");
}

#[cfg(not(feature = "bundled"))]
fn bundled() -> Option<PathBuf> {
    None
}

#[cfg(feature = "bundled")]
fn bundled() -> Option<PathBuf> {
    let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../..");
    if !root.join("plugins/c-api/include/nautilus/c/engine.h").exists() {
        panic!("the feature `bundled` needs the sources of Nautilus around this crate: use a git or path dependency");
    }
    for directory in ["CMakeLists.txt", "nautilus/include", "nautilus/src", "plugins"] {
        println!("cargo:rerun-if-changed={}", root.join(directory).display());
    }
    let on = |name: &str| {
        if env::var_os(format!("CARGO_FEATURE_{name}")).is_some() {
            "ON"
        } else {
            "OFF"
        }
    };
    let built = cmake::Config::new(&root)
        .profile("Release")
        .generator("Ninja")
        .build_target("nautilus-c")
        .define("ENABLE_C_API_SHARED_LIBRARY", "ON")
        .define("NAUTILUS_C_API_PLUGINS", "all")
        .define("ENABLE_MLIR_BACKEND", on("MLIR"))
        // inlines C++ functions only
        .define("ENABLE_INLINING_PLUGIN", "OFF")
        .define("ENABLE_GPU_PLUGIN", on("PLUGIN_GPU"))
        .define("ENABLE_CACHE_PLUGIN", on("PLUGIN_CACHE"))
        .define("ENABLE_TESTS", "OFF")
        .build();
    Some(built.join("build/plugins/c-api/shared"))
}

/// A plugin that is missing would be an unresolved symbol, whose message does not say what to do.
fn check_plugins(directory: &Path) {
    let library = ["libnautilus-c.so", "libnautilus-c.dylib"]
        .iter()
        .map(|name| directory.join(name));
    let Some(library) = library.into_iter().find(|path| path.exists()) else {
        panic!("there is no libnautilus-c in {}", directory.display());
    };
    println!("cargo:rerun-if-changed={}", library.display());
    let bytes = fs::read(&library).unwrap_or_else(|e| panic!("cannot read {}: {e}", library.display()));
    for (plugin, function) in PLUGINS {
        let wanted = env::var_os(format!("CARGO_FEATURE_PLUGIN_{}", plugin.to_uppercase())).is_some();
        if wanted
            && !bytes
                .windows(function.len())
                .any(|window| window == function.as_bytes())
        {
            panic!(
                "{} was built without the plugin `{plugin}`: configure Nautilus with -DNAUTILUS_C_API_PLUGINS=all, or \
                 disable the feature `plugin-{plugin}`",
                library.display()
            );
        }
    }
}
