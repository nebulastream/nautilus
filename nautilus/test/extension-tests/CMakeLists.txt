# The extension registry has process-wide state (it freezes at the first reader), so its tests are a binary of their own
# with a test-only reset, independent of the order of test cases.
nautilus_add_test(nautilus-extension-tests SOURCES
        ExtensionRegistryTest.cpp
        VerifierExtensionTest.cpp
        TextExtensionTest.cpp
        ExtensionConversionTest.cpp
)
