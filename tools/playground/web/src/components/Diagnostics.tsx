import type { Diagnostics as DiagnosticsData } from '../api';
import type { EditorMarker as Marker } from './Editor';

const PHASE_MESSAGES: Record<string, string> = {
	input: 'The NIR was rejected.',
	compile: 'Your code failed to compile.',
	link: 'Linking failed — this is likely a playground bug, not yours.',
	trace: 'The tracing run was killed — most likely an infinite loop or a crash in your code.',
	pipeline: 'The Nautilus compilation pipeline reported an error.',
	timeout: 'The job exceeded its time limit.',
	oom: 'The job exceeded its memory limit.',
	internal: 'Internal playground error.',
};

export function DiagnosticsPanel({ diagnostics }: { diagnostics: DiagnosticsData }) {
	if (!diagnostics.phase) {
		return null;
	}
	const detail =
		diagnostics.phase === 'compile'
			? diagnostics.compilerStderr
			: diagnostics.phase === 'link'
				? diagnostics.linkStderr
				: diagnostics.pipelineError || diagnostics.runStderr || diagnostics.compilerStderr;

	return (
		<div className="diagnostics">
			<div className="diagnostics-headline">{PHASE_MESSAGES[diagnostics.phase] ?? 'The job failed.'}</div>
			{detail && <pre className="diagnostics-detail">{detail}</pre>}
		</div>
	);
}

/** The position of an error of the NIR parser: `NIR-P003 at LINE:COL: message`. */
export function markersFromNirError(error: string): Marker[] {
	return [...error.matchAll(/^\S+ at (\d+):(\d+): (.*)$/gm)].map((match) => ({
		line: Number(match[1]),
		column: Number(match[2]),
		message: match[3],
		severity: 'error',
	}));
}

/** Parses `user_module.cpp:LINE:COL: error|warning: message` clang lines. */
export function markersFromClangStderr(stderr: string): Marker[] {
	const markers: Marker[] = [];
	const re = /user_module\.cpp:(\d+):(\d+):\s+(error|warning):\s+(.*)/g;
	let match: RegExpExecArray | null;
	while ((match = re.exec(stderr)) !== null) {
		markers.push({
			line: Number.parseInt(match[1], 10),
			column: Number.parseInt(match[2], 10),
			message: match[4],
			severity: match[3] as 'error' | 'warning',
		});
	}
	return markers;
}
