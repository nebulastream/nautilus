nautilus_add_test(nautilus-callsites-tests SOURCES CallSitesTest.cpp SharedCallTest.cpp)
nautilus_keep_call_sites(nautilus-callsites-tests)
# What the pass has to prevent must be allowed, whatever flags the target `nautilus` gives to its users.
set_source_files_properties(CallSitesTest.cpp SharedCallTest.cpp PROPERTIES
        COMPILE_OPTIONS "-O2;-foptimize-sibling-calls;-mllvm;-enable-tail-merge=true;-mllvm;-simplifycfg-sink-common=true")
