import { useEffect, useMemo, useRef, useState } from 'react';
import { Anchor, Badge, SegmentedControl } from '@mantine/core';
import { useDebouncedValue, useMediaQuery } from '@mantine/hooks';
import { decodeShareHash, encodeShareHash } from './lib/permalink';
import { describeCompile } from './lib/describe';
import { linkedStage, sourceLineColors } from './lib/sourceLines';
import {
	compile,
	fetchExamples,
	fetchMeta,
	type Backend,
	type CompileOptions,
	type CompileResult,
	type Example,
	type Meta,
	type SourceInput,
	type Stage,
} from './api';
import { Editor, type EditorMarker, type LineLinks } from './components/Editor';
import { STATUS_COLORS, Toolbar, type StatusKind } from './components/Toolbar';
import { StageTabs } from './components/StageTabs';
import { StageView } from './components/StageView';
import { StatisticsView } from './components/StatisticsView';
import { CompareMenu } from './components/CompareMenu';
import { DiffEditor } from './components/DiffEditor';
import { RunPanel } from './components/RunPanel';
import { DiagnosticsPanel, markersFromClangStderr, markersFromNirError } from './components/Diagnostics';

const SKELETON = `#include <nautilus/Engine.hpp>
#include <nautilus/val.hpp>

using namespace nautilus;

// Register one or more functions on the module. Lambdas need an explicit
// val<>-typed signature: registerFunction<val<R>(val<Args>...)>(name, lambda).
void playground_register(engine::NautilusModule& m) {
	m.registerFunction<val<int32_t>(val<int32_t>, val<int32_t>)>(
	    "add", [](val<int32_t> a, val<int32_t> b) { return a + b; });
}
`;

/** What the NIR editor starts with, until a dump is opened or pasted. */
const NIR_SKELETON = `nir 1.0

; Paste a .nir dump here (dump.after_nir_conversion=true writes one), or open a file.
func export @sumTo : (i32) -> i64 {
^b0(%0: i32):
  br ^b1(0:i32, 0:i64)
^b1(%2: i32, %3: i64):
  %4 = cmp.lt.s %2, %0
  condbr %4, ^b2, ^b3
^b2:
  %6 = cast.sext %2 : i64
  %7 = add %3, %6
  %8 = add %2, 1:i32
  br ^b1(%8, %7)
^b3:
  ret %3
}
`;

const DEFAULT_EXAMPLE_ID = '02_loops';

/** A result with what it was made from. */
interface Compiled {
	result: CompileResult;
	source: string;
	input: SourceInput;
	/** The backend and the passes, to tell two results apart. */
	label: string;
}

const isShown = (stage: Stage) => stage.phase !== 'graph';

export function App() {
	const [input, setInput] = useState<SourceInput>('cpp');
	// One text per kind of input, so that switching between them loses nothing.
	const [sources, setSources] = useState({ cpp: SKELETON, nir: NIR_SKELETON });
	const source = sources[input];
	const setSource = (kind: SourceInput, text: string) => setSources((current) => ({ ...current, [kind]: text }));
	const [backend, setBackend] = useState<Backend>('mlir');
	const [options, setOptions] = useState<CompileOptions>({});
	const [examples, setExamples] = useState<Example[]>([]);
	const [meta, setMeta] = useState<Meta | null>(null);
	const [exampleId, setExampleId] = useState('');
	const [compiled, setCompiled] = useState<Compiled | null>(null);
	/** The result that later ones are compared with. */
	const [pinned, setPinned] = useState<Compiled | null>(null);
	const [linking, setLinking] = useState(true);
	const [hoveredLine, setHoveredLine] = useState<number | undefined>();
	const [revealInSource, setRevealInSource] = useState<{ line: number } | null>(null);
	const [revealInOutput, setRevealInOutput] = useState<{ line: number } | null>(null);
	const [status, setStatus] = useState('loading…');
	const [statusKind, setStatusKind] = useState<StatusKind>('ready');
	const [busy, setBusy] = useState(false);
	const [activeKey, setActiveKey] = useState<string>('');
	// On phones the editor and the inspector do not fit side by side: one of
	// them is shown at a time and a switch under the toolbar flips between them.
	const isMobile = useMediaQuery('(max-width: 48em)');
	const [mobilePane, setMobilePane] = useState<'code' | 'output'>('code');
	const showCode = !isMobile || mobilePane === 'code';
	const showOutput = !isMobile || mobilePane === 'output';
	const userEditedRef = useRef(false);
	const autoCompiledRef = useRef(false);
	const sourceRef = useRef(source);
	sourceRef.current = source;
	const inputRef = useRef(input);
	inputRef.current = input;
	const backendRef = useRef(backend);
	backendRef.current = backend;
	const optionsRef = useRef(options);
	optionsRef.current = options;

	const doCompile = async (override: { source?: string; input?: SourceInput; backend?: Backend } = {}) => {
		const compileSource = override.source ?? sourceRef.current;
		const compileInput = override.input ?? inputRef.current;
		const compileBackend = override.backend ?? backendRef.current;
		const compileOptions = optionsRef.current;
		setBusy(true);
		setStatus('submitting…');
		setStatusKind('working');
		try {
			const view = await compile(compileSource, compileInput, compileBackend, compileOptions, (progress) => {
				if (progress.status === 'queued') {
					setStatus(progress.queuePosition ? `queued (#${progress.queuePosition})` : 'queued');
				} else if (progress.status === 'running') {
					setStatus('compiling…');
				}
			});
			if (view.result) {
				const { stages, statistics, explanation, functions } = view.result;
				setCompiled({
					result: view.result,
					source: compileSource,
					input: compileInput,
					label: describeCompile(compileBackend, compileOptions),
				});
				setMobilePane('output');
				if (view.result.status === 'done') {
					setStatus(`done in ${(view.result.timings.totalMs / 1000).toFixed(1)}s`);
					setStatusKind('done');
				} else {
					setStatus(`failed (${view.result.diagnostics.phase ?? 'unknown'})`);
					setStatusKind('failed');
				}
				setActiveKey((current) => {
					const available = [
						...stages.map((s) => s.key),
						...(statistics?.length ? ['statistics'] : []),
						...(explanation ? ['explain'] : []),
						...(functions?.length ? ['run'] : []),
					];
					return available.includes(current) ? current : (stages[0]?.key ?? '');
				});
			} else {
				setStatus(`failed: ${view.error ?? 'unknown error'}`);
				setStatusKind('failed');
			}
		} catch (error) {
			setStatus(`error: ${error instanceof Error ? error.message : String(error)}`);
			setStatusKind('failed');
		} finally {
			setBusy(false);
		}
	};

	// First run: a `#code=` permalink takes precedence — restore the shared
	// snippet. Otherwise load the default example. Nothing is compiled until the
	// user clicks Compile (or presses Ctrl/Cmd+Enter): every compile can start a
	// container, so a page view alone must not cost anything. The guard keeps user
	// edits untouched.
	useEffect(() => {
		void fetchMeta().then(setMeta);
	}, []);

	useEffect(() => {
		void fetchExamples().then((loaded) => {
			setExamples(loaded);
			setStatus('ready');
			if (autoCompiledRef.current || userEditedRef.current) {
				return;
			}
			autoCompiledRef.current = true;
			const shared = decodeShareHash(window.location.hash);
			if (shared) {
				setInput(shared.input);
				setSource(shared.input, shared.source);
				inputRef.current = shared.input;
				setBackend(shared.backend);
				setOptions(shared.options);
				backendRef.current = shared.backend;
				optionsRef.current = shared.options;
				return;
			}
			const example = loaded.find((x) => x.id === DEFAULT_EXAMPLE_ID) ?? loaded[0];
			if (example) {
				setSource('cpp', example.source);
				setExampleId(example.id);
			}
		});
		// eslint-disable-next-line react-hooks/exhaustive-deps
	}, []);

	// Window-level fallback for Ctrl/Cmd+Enter (the editor handles its own).
	useEffect(() => {
		const handler = (event: KeyboardEvent) => {
			if ((event.ctrlKey || event.metaKey) && event.key === 'Enter' && !busy) {
				event.preventDefault();
				void doCompile();
			}
		};
		window.addEventListener('keydown', handler);
		return () => window.removeEventListener('keydown', handler);
		// eslint-disable-next-line react-hooks/exhaustive-deps
	}, [busy]);

	// A result of the other kind of input stays, for when the user switches back.
	const shown = compiled?.input === input ? compiled : null;
	const result = shown?.result ?? null;

	const markers: EditorMarker[] = useMemo(() => {
		switch (result?.diagnostics.phase) {
			case 'compile':
				return markersFromClangStderr(result.diagnostics.compilerStderr);
			case 'input':
				return markersFromNirError(result.diagnostics.pipelineError);
			default:
				return [];
		}
	}, [result]);

	// NIR needs no compile to be looked at: its graph is drawn from the text in
	// the editor, once the user stops typing.
	const [settledNir] = useDebouncedValue(sources.nir, 400);
	const inputStage = useMemo<Stage | null>(
		() =>
			input === 'nir'
				? { key: 'input', title: 'Graph of the input', phase: 'input', lang: 'nautilus-ir', order: -1, text: settledNir, truncated: false }
				: null,
		[input, settledNir],
	);
	const stages = useMemo(() => [...(inputStage ? [inputStage] : []), ...(result?.stages ?? []).filter(isShown)], [inputStage, result]);
	const extraTabs = [
		...(result?.statistics?.length ? [{ key: 'statistics', title: 'Statistics' }] : []),
		...(result?.explanation ? [{ key: 'explain', title: 'Explain' }] : []),
		...(result?.functions?.length ? [{ key: 'run', title: 'Run' }] : []),
	];
	const resolvedKey = extraTabs.some(({ key }) => key === activeKey) || stages.some(({ key }) => key === activeKey) ? activeKey : (stages[0]?.key ?? '');
	const activeStage = stages.find((s) => s.key === resolvedKey);

	const baseline = pinned && shown && pinned !== shown ? pinned : null;

	// The lines of the output link to those of the source for as long as the
	// editor shows what was compiled.
	const linkable = input === 'cpp' && shown !== null && shown.source === source;
	const linkColors = useMemo(() => sourceLineColors(result?.stages ?? []), [result]);
	const linksFor = (stage: Stage): LineLinks | undefined =>
		linkable && linking
			? {
					lines: linkedStage(stage).lines,
					colors: linkColors,
					active: hoveredLine,
					onHover: setHoveredLine,
					onSelect: (line) => setRevealInSource({ line }),
					reveal: revealInOutput,
				}
			: undefined;
	/** The lines of the source that the stage on display comes from; each one is linked to itself. */
	const sourceLines = useMemo(() => {
		const lines: Array<number | undefined> = [];
		for (const line of activeStage ? linkedStage(activeStage).lines : []) {
			if (line !== undefined) {
				lines[line - 1] = line;
			}
		}
		return Array.from(lines);
	}, [activeStage]);
	const sourceLinks: LineLinks | undefined =
		linkable && linking
			? {
					lines: sourceLines,
					colors: linkColors,
					active: hoveredLine,
					onHover: setHoveredLine,
					onSelect: (line) => setRevealInOutput({ line }),
					reveal: revealInSource,
				}
			: undefined;

	const selectedExample = examples.find((x) => x.id === exampleId);

	const openFile = async (file: File) => {
		const text = await file.text();
		// a dump starts with its version, whatever its name is
		const kind: SourceInput = /\.nir$/i.test(file.name) || /^\s*nir \d/.test(text) ? 'nir' : 'cpp';
		userEditedRef.current = true;
		setInput(kind);
		setSource(kind, text);
		if (kind === 'cpp') {
			setExampleId('');
		} else {
			setActiveKey('input');
			setMobilePane('output');
		}
		setStatus('ready');
		setStatusKind('ready');
	};

	const makeShareUrl = () => {
		const hash = encodeShareHash({ source: sourceRef.current, input: inputRef.current, backend: backendRef.current, options: optionsRef.current });
		window.history.replaceState(null, '', hash);
		return `${window.location.origin}${window.location.pathname}${hash}`;
	};
	const baselineLabel = baseline ? (baseline.source === shown?.source ? baseline.label : `${baseline.label} (earlier source)`) : '';
	const statisticsBaseline = useMemo(
		() => (baseline ? { statistics: baseline.result.statistics ?? [], label: baselineLabel, currentLabel: shown?.label ?? '' } : undefined),
		[baseline, baselineLabel, shown],
	);
	const statusDetail = result
		? `queue ${result.timings.queueMs} ms · sandbox ${result.timings.sandboxMs} ms · total ${result.timings.totalMs} ms`
		: undefined;

	return (
		<div className="app">
			<Toolbar
				input={input}
				onInputChange={(kind) => {
					userEditedRef.current = true;
					setInput(kind);
				}}
				onOpenFile={(file) => void openFile(file)}
				backend={backend}
				onBackendChange={setBackend}
				options={options}
				onOptionsChange={setOptions}
				examples={examples}
				selectedExampleId={input === 'cpp' ? exampleId : ''}
				onExampleSelect={(example) => {
					setInput('cpp');
					setSource('cpp', example.source);
					setExampleId(example.id);
					userEditedRef.current = false;
					// Picking an example is an explicit user action, so it compiles right away.
					void doCompile({ source: example.source, input: 'cpp' });
				}}
				onCompile={() => void doCompile()}
				makeShareUrl={makeShareUrl}
				status={status}
				statusKind={statusKind}
				statusDetail={statusDetail}
				busy={busy}
			/>
			{isMobile && (
				<div className="mobile-switch">
					<SegmentedControl
						fullWidth
						size="xs"
						value={mobilePane}
						onChange={(value) => setMobilePane(value as 'code' | 'output')}
						data={[
							{ value: 'code', label: 'Code' },
							{ value: 'output', label: result || input === 'nir' ? 'Output' : 'Output (not compiled yet)' },
						]}
					/>
					<Badge
						className={`status-pill status-${statusKind}`}
						variant="light"
						color={STATUS_COLORS[statusKind]}
						size="md"
						radius="xl"
						style={{ textTransform: 'none', flexShrink: 0 }}
					>
						{status}
					</Badge>
				</div>
			)}
			<main className="panes">
				<section className={showCode ? 'pane editor-pane' : 'pane editor-pane pane-hidden'}>
					<Editor
						value={source}
						onChange={(value) => {
							userEditedRef.current = true;
							if (input === 'cpp' && exampleId && value !== selectedExample?.source) {
								setExampleId('');
							}
							setSource(input, value);
						}}
						language={input === 'cpp' ? 'cpp' : 'nautilus-ir'}
						markers={markers}
						links={sourceLinks}
						onSubmit={() => void doCompile()}
						wordWrap
					/>
				</section>
				<section className={showOutput ? 'pane inspector-pane' : 'pane inspector-pane pane-hidden'}>
					{result?.diagnostics.phase && <DiagnosticsPanel diagnostics={result.diagnostics} />}
					{stages.length > 0 ? (
						<>
							<StageTabs stages={stages} extraTabs={extraTabs} activeKey={resolvedKey} onSelect={setActiveKey}>
								{shown && (
									<CompareMenu
										backend={shown.result.backend}
										busy={busy}
										pinned={pinned !== null}
										onPin={() => setPinned(shown)}
										onUnpin={() => setPinned(null)}
										onCompareWith={(other) => {
											setPinned(shown);
											setBackend(other);
											void doCompile({ backend: other });
										}}
									/>
								)}
							</StageTabs>
							{pinned && (
								<div className="compare-bar">
									{baseline ? (
										<span>
											Comparing <b>{baselineLabel}</b> with <b>{shown?.label}</b>
										</span>
									) : (
										<span>
											Pinned <b>{pinned.label}</b>. Change the backend, the passes or the code, and compile to compare.
										</span>
									)}
									<Anchor component="button" size="xs" onClick={() => setPinned(null)}>
										Unpin
									</Anchor>
								</div>
							)}
							<div className="stage-content">
								{resolvedKey === 'statistics' && (
									<StatisticsView statistics={result?.statistics ?? []} baseline={statisticsBaseline} />
								)}
								{resolvedKey === 'explain' &&
									(baseline?.result.explanation ? (
										<DiffEditor original={baseline.result.explanation} modified={result?.explanation ?? ''} language="plaintext" sideBySide />
									) : (
										<Editor value={result?.explanation ?? ''} language="plaintext" readOnly />
									))}
								{/* Stays mounted, with what was entered and the last result. */}
								{shown && result?.functions?.length ? (
									<div className={resolvedKey === 'run' ? 'stage-body' : 'pane-hidden'}>
										<RunPanel
											functions={result.functions}
											source={source}
											input={input}
											backend={backend}
											options={options}
											stale={shown.source !== source}
										/>
									</div>
								) : null}
								{activeStage && (
									<StageView
										stage={activeStage}
										stages={stages}
										linksFor={linksFor}
										linking={{ available: linkable, enabled: linking, onChange: setLinking }}
										baseline={
											baseline
												? {
														label: baselineLabel,
														currentLabel: shown?.label ?? '',
														stages: baseline.result.stages,
														sameSource: baseline.source === source,
													}
												: undefined
										}
									/>
								)}
							</div>
						</>
					) : result ? null : (
						<div className="placeholder">
							<h2>Welcome to the Nautilus Playground</h2>
							<p>
								Write a Nautilus module in the editor — multiple <code>val&lt;T&gt;</code> functions per module —
								pick a backend, and hit <b>Compile</b> (Ctrl/Cmd+Enter).
							</p>
							<p>
								You will see every stage of the pipeline: the NIR the tracer records, the NIR after the
								conversion to SSA and after each optimization pass, a control-flow graph, and the code the
								selected backend generates. Lines that come from the same line of your code have the same color.
							</p>
							<p>
								The <b>Run</b> tab calls a function with arguments you enter, <b>Compare</b> puts two backends or pass
								settings side by side, and <b>NIR</b> above the editor opens a dump instead of C++.
							</p>
						</div>
					)}
				</section>
			</main>
			{meta && (
				<footer className="footer">
					<a
						href={`https://github.com/nebulastream/nautilus/commit/${meta.version.commit}`}
						target="_blank"
						rel="noreferrer"
					>
						commit {meta.version.commit}
					</a>
					<span> · deployed {new Date(meta.version.deployedAt).toLocaleString()}</span>
				</footer>
			)}
		</div>
	);
}
