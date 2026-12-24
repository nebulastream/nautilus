//! What must not compile, and what the compiler says then. The messages differ between versions of Rust: the expected
//! ones are those of the version in `NAUTILUS_UI_TESTS`, and nothing is compared without it.
#[test]
fn mistakes_do_not_compile() {
    let cases = trybuild::TestCases::new();
    if std::env::var_os("NAUTILUS_UI_TESTS").is_some() {
        cases.compile_fail("tests/ui/*.rs");
    }
}
