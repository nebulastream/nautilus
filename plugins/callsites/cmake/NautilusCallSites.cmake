# NautilusCallSites.cmake
#
# nautilus_keep_call_sites(<target>) compiles <target> with KeepCallSitesPass (plugins/callsites), which keeps every call of
# the source a call of its own. The pass only loads into the clang whose LLVM it was built with, so <target> needs the same
# compiler as Nautilus.
#
# This file is included from the top-level CMakeLists.txt and by an installed Nautilus, so that callers can use the function
# whether or not the pass is built. Without the pass it only warns.

include_guard(GLOBAL)

function(nautilus_keep_call_sites target)
    if (TARGET KeepCallSitesPass)
        set(pass KeepCallSitesPass)
        add_dependencies(${target} KeepCallSitesPassDependency)
    elseif (TARGET nautilus::KeepCallSitesPass)
        set(pass nautilus::KeepCallSitesPass)
    else ()
        message(WARNING "nautilus_keep_call_sites(${target}) does nothing: the pass is not available. It needs "
                "ENABLE_CALL_SITES_PLUGIN=ON, clang 19 to 22 and the LLVM development files of the same version.")
        return()
    endif ()
    if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(WARNING "nautilus_keep_call_sites(${target}) needs clang, the build uses ${CMAKE_CXX_COMPILER_ID}. "
                "Skipping.")
        return()
    endif ()
    target_compile_options(${target} PRIVATE "$<$<COMPILE_LANGUAGE:C,CXX>:-fpass-plugin=$<TARGET_FILE:${pass}>>")
endfunction()
