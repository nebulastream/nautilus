# NautilusLint.cmake
#
# nautilus_lint(<target>) runs the Nautilus clang-tidy checks (plugins/lint) while <target> is compiled: it loads the compiler
# plugin NautilusClangPlugin into clang. The checks report C++ code that Nautilus traces wrongly or inefficiently as compiler
# warnings. The plugin only loads into the clang it was built against, so the function needs the same compiler.
#
# Like NautilusInline.cmake, this file is included from the top-level CMakeLists.txt and installed, so that callers can use
# nautilus_lint() whether or not the lint plugin is built. Without the plugin the function only warns.

include_guard(GLOBAL)

function(nautilus_lint target)
	if (TARGET NautilusClangPlugin)
		set(plugin NautilusClangPlugin)
	elseif (TARGET nautilus::NautilusClangPlugin)
		set(plugin nautilus::NautilusClangPlugin)
	else ()
		message(WARNING "nautilus_lint(${target}) called but the lint plugin is not available. Build Nautilus with "
				"ENABLE_LINT_PLUGIN=ON and the clang development files (libclang-<version>-dev). Skipping.")
		return()
	endif ()
	if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
		message(WARNING "nautilus_lint(${target}) needs clang, the build uses ${CMAKE_CXX_COMPILER_ID}. Skipping.")
		return()
	endif ()
	if (TARGET ${plugin})
		get_target_property(imported ${plugin} IMPORTED)
		if (NOT imported)
			add_dependencies(${target} ${plugin})
		endif ()
	endif ()
	target_compile_options(${target} PRIVATE
			"SHELL:-fplugin=$<TARGET_FILE:${plugin}>"
			"SHELL:-Xclang -add-plugin -Xclang clang-tidy"
			"SHELL:-Xclang -plugin-arg-clang-tidy -Xclang -checks=-*,nautilus-*")
endfunction()
