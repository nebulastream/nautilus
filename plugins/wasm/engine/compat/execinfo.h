#pragma once

// The tracer of the core includes this header, which Emscripten does not have. Nothing calls the function: a C++
// function is not traced in WebAssembly (CompilationPipeline::compileToIR).
inline int backtrace(void** /*buffer*/, int /*size*/) {
	return 0;
}
