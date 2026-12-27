import type { Backend, CompileOptions } from '../api';
import { normalizePassConfig, presetLabel } from './passes';

/** The settings of a compile in a few words: `mlir · inlining, LICM`. */
export function describeCompile(backend: Backend, options: CompileOptions): string {
	const parts: string[] = [];
	if (options.enableInlining) {
		parts.push('inlining');
	}
	if (options.enableLICM) {
		parts.push('LICM');
	}
	if (options.enableStrengthReduction) {
		parts.push('strength reduction');
	}
	if (options.enableVectorization) {
		parts.push('vectorization');
	}
	if (backend === 'mlir') {
		const mlir = normalizePassConfig(options.mlirPasses);
		const llvm = normalizePassConfig(options.llvmPasses);
		if (options.enableDwarf) {
			parts.push('DWARF');
		}
		if (mlir.preset !== 'default') {
			parts.push(`MLIR ${presetLabel(mlir)}`);
		}
		if (llvm.preset !== 'default') {
			parts.push(`LLVM ${presetLabel(llvm)}`);
		}
	}
	return parts.length > 0 ? `${backend} · ${parts.join(', ')}` : backend;
}
