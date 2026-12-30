
add_subdirectory(backends)

# JitSymbolRegistry is unconditional: it is a plain address->name table with no
# compiler dependencies, and a build without a JIT backend simply leaves it empty
# rather than failing to link for a consumer that queries it.
add_source_files(nautilus CompilationPipeline.cpp TieredCompiler.cpp ModuleCache.cpp ModuleFunction.cpp PromotionService.cpp RemovedOptions.cpp Engine.cpp DumpHandler.cpp CompilationStatistics.cpp JitSymbolRegistry.cpp)
