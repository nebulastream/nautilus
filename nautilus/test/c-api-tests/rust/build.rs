//! Generates the bindings from the headers, without a line of help, and links libnautilus-c. CMakeLists.txt sets the
//! variables.
use std::{env, path::PathBuf};

fn variable(name: &str) -> String {
    println!("cargo:rerun-if-env-changed={name}");
    env::var(name).unwrap_or_else(|_| panic!("{name} is not set: run this test with ctest"))
}

fn main() {
    let include = variable("NAUTILUS_INCLUDE_DIR");
    let library = variable("NAUTILUS_C_LIBRARY_DIR");
    println!("cargo:rerun-if-changed={include}/nautilus/c");
    println!("cargo:rustc-link-search=native={library}");
    println!("cargo:rustc-link-lib=dylib=nautilus-c");
    println!("cargo:rustc-link-arg=-Wl,-rpath,{library}");
    bindgen::Builder::default()
        .header_contents(
            "nautilus.h",
            "#include <nautilus/c/image.h>\n#include <nautilus/c/ir.h>\n",
        )
        .clang_args(["-std=c11".to_string(), format!("-I{include}")])
        .allowlist_item("([Nn]autilus|NAUTILUS).*")
        .prepend_enum_name(false)
        .generate()
        .expect("bindgen cannot read the headers")
        .write_to_file(PathBuf::from(variable("OUT_DIR")).join("nautilus.rs"))
        .unwrap();
}
