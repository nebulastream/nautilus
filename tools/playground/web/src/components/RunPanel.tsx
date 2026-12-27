import { Fragment, useMemo, useState } from 'react';
import { Badge, Button, Chip, Group, Select, Text, TextInput } from '@mantine/core';
import {
	run, RUN_BACKENDS, type Backend, type BackendRun, type CallArgument, type CompileOptions, type FunctionInfo, type RunResult, type SourceInput,
} from '../api';
import { BUFFER_TYPES, defaultArgument, isPassable, parseSignature, toCallArgument, type ArgumentInput } from '../lib/signature';
import { DiagnosticsPanel } from './Diagnostics';

interface RunPanelProps {
	/** The functions of the last compile. */
	functions: FunctionInfo[];
	/** What the editor holds, which is what runs. */
	source: string;
	input: SourceInput;
	backend: Backend;
	options: CompileOptions;
	/** Whether the source changed since `functions` was made. */
	stale: boolean;
}

interface Finished {
	result: RunResult;
	/** The call that was made, for the headings. */
	args: CallArgument[];
}

function showArgument(argument: CallArgument): string {
	if (typeof argument === 'string') {
		return argument;
	}
	const shown = argument.values.slice(0, 12).join(', ');
	return `${argument.buffer}[${argument.values.length}] {${shown}${argument.values.length > 12 ? ', …' : ''}}`;
}

/** Everything the call did that a caller can see, to compare the backends. */
function outcomeOf(run: BackendRun): string {
	const [call] = run.calls ?? [];
	// two backends may return different NaNs, and the type of an exception says more than its text
	return JSON.stringify([call?.result?.value, call?.exception?.type, call?.buffers, call ? undefined : run.error?.phase]);
}

function Outcome({ run }: { run: BackendRun }) {
	const [call] = run.calls ?? [];
	if (!call) {
		return (
			<span className="run-error">
				{run.error?.phase}: {[run.error?.message, ...(run.error?.diagnostics ?? [])].join('\n')}
			</span>
		);
	}
	if (call.exception) {
		return (
			<span className="run-error">
				threw {call.exception.type}: {call.exception.message}
			</span>
		);
	}
	if (!call.result) {
		return <span className="run-void">returned</span>;
	}
	return (
		<>
			<b>{call.result.value}</b>
			<span className="run-bits">
				{call.result.type}
				{call.result.bits ? ` · ${call.result.bits}` : ''}
			</span>
		</>
	);
}

/** Calls a function of the module with the arguments of a form, on one or more backends. */
export function RunPanel({ functions, source, input, backend, options, stale }: RunPanelProps) {
	const callable = useMemo(() => functions.filter((f) => f.exported), [functions]);
	const [name, setName] = useState('');
	/** What was entered, by function, so that switching between them loses nothing. */
	const [entered, setEntered] = useState<Record<string, ArgumentInput[]>>({});
	const [chosen, setChosen] = useState<Backend[] | null>(null);
	const [busy, setBusy] = useState(false);
	const [status, setStatus] = useState('');
	const [finished, setFinished] = useState<Finished | null>(null);

	const active = callable.find((f) => f.name === name) ?? callable[0];
	const signature = active ? parseSignature(active.signature) : null;
	if (!active || !signature) {
		return <div className="stats-empty">The module has no function to call.</div>;
	}

	const parameters = signature.parameters;
	const inputs = parameters.map((parameter, index) => entered[active.signature + active.name]?.[index] ?? defaultArgument(parameter));
	const backends = chosen ?? [RUN_BACKENDS.includes(backend) ? backend : 'cpp'];
	const setInput = (index: number, change: Partial<ArgumentInput>) =>
		setEntered({ ...entered, [active.signature + active.name]: inputs.map((value, i) => (i === index ? { ...value, ...change } : value)) });

	const start = async () => {
		const args = parameters.map((parameter, index) => toCallArgument(parameter, inputs[index]));
		setBusy(true);
		setFinished(null);
		setStatus('submitting…');
		try {
			const view = await run(source, input, backends, options, [{ function: active.name, args }], (progress) =>
				setStatus(progress.status === 'queued' ? 'queued' : 'running…'),
			);
			if (view.result) {
				setFinished({ result: view.result, args });
				setStatus('');
			} else {
				setStatus(`failed: ${view.error ?? 'unknown error'}`);
			}
		} catch (error) {
			setStatus(`error: ${error instanceof Error ? error.message : String(error)}`);
		} finally {
			setBusy(false);
		}
	};

	const unpassable = parameters.find((parameter) => !isPassable(parameter));
	const results = finished?.result.results ?? [];
	const disagree = new Set(results.map(outcomeOf)).size > 1;

	return (
		<form
			className="run-view"
			onSubmit={(event) => {
				event.preventDefault();
				void start();
			}}
		>
			<Group gap="sm" align="end">
				<Select
					label="Function"
					size="xs"
					w={220}
					value={active.name}
					data={callable.map((f) => f.name)}
					onChange={(value) => value && setName(value)}
					comboboxProps={{ shadow: 'md' }}
					allowDeselect={false}
				/>
				<Text size="xs" c="dimmed" ff="monospace" pb={6}>
					{active.signature}
				</Text>
			</Group>
			{parameters.map((parameter, index) => (
				<Group key={index} gap="xs" align="end" wrap="nowrap">
					{parameter.type === 'bool' ? (
						<Select
							label={`Argument ${index} (bool)`}
							size="xs"
							w={220}
							value={inputs[index].text}
							data={['true', 'false']}
							onChange={(value) => value && setInput(index, { text: value })}
							allowDeselect={false}
						/>
					) : parameter.type === 'ptr' ? (
						<>
							<Select
								label={`Argument ${index} (ptr)`}
								size="xs"
								w={110}
								value={inputs[index].buffer}
								data={[...BUFFER_TYPES.map((type) => ({ value: type, label: `${type}[]` })), { value: 'null', label: 'null' }]}
								onChange={(value) => value && setInput(index, { buffer: value })}
								allowDeselect={false}
							/>
							<TextInput
								aria-label={`Values of argument ${index}`}
								size="xs"
								style={{ flex: 1 }}
								disabled={inputs[index].buffer === 'null'}
								value={inputs[index].text}
								onChange={(event) => setInput(index, { text: event.currentTarget.value })}
								spellCheck={false}
							/>
						</>
					) : (
						<TextInput
							label={`Argument ${index} (${parameter.type}${parameter.extension ? `, ${parameter.extension}` : ''})`}
							size="xs"
							w={220}
							disabled={!isPassable(parameter)}
							value={inputs[index].text}
							onChange={(event) => setInput(index, { text: event.currentTarget.value })}
							spellCheck={false}
							autoComplete="off"
						/>
					)}
				</Group>
			))}
			<Group gap="xs">
				<Text size="xs" c="dimmed">
					Run on
				</Text>
				<Chip.Group multiple value={backends} onChange={(value) => setChosen(value as Backend[])}>
					{RUN_BACKENDS.map((name) => (
						<Chip key={name} value={name} size="xs">
							{name}
						</Chip>
					))}
				</Chip.Group>
			</Group>
			<Group gap="sm">
				<Button type="submit" size="xs" loading={busy} disabled={backends.length === 0 || unpassable !== undefined}>
					Run
				</Button>
				<Text size="xs" c="dimmed">
					{unpassable ? `A value of type ${unpassable.type} cannot be entered here.` : status}
				</Text>
			</Group>
			{stale && (
				<Text size="xs" c="dimmed">
					The source changed since the last compile. Run uses what the editor holds now; compile again if you changed a signature.
				</Text>
			)}
			{finished?.result.diagnostics.phase && <DiagnosticsPanel diagnostics={finished.result.diagnostics} />}
			{results.length > 0 && (
				<section className="run-results">
					<Group gap="xs" mb={6}>
						<h3 className="stats-group-title" style={{ margin: 0 }}>
							Result
						</h3>
						{results.length > 1 && (
							<Badge size="sm" variant="light" color={disagree ? 'red' : 'nautilus'} style={{ textTransform: 'none' }}>
								{disagree ? 'the backends disagree' : 'the backends agree'}
							</Badge>
						)}
					</Group>
					<table className="stats-table run-table">
						<tbody>
							{results.map((entry) => (
								<Fragment key={entry.backend}>
									<tr>
										<td className="stats-key">{entry.backend}</td>
										<td>
											<Outcome run={entry} />
										</td>
									</tr>
									{(entry.calls?.[0]?.buffers ?? []).map((contents, index) => (
										<tr key={index}>
											<td className="stats-key">buffer {index} after the call</td>
											<td className="run-buffer">{contents.join(', ')}</td>
										</tr>
									))}
								</Fragment>
							))}
						</tbody>
					</table>
					<Text size="xs" c="dimmed" mt={8} ff="monospace" style={{ overflowWrap: 'anywhere' }}>
						{active.name}({finished?.args.map(showArgument).join(', ')})
					</Text>
				</section>
			)}
			{finished && finished.result.diagnostics.runStdout.trim() !== '' && (
				<section>
					<h3 className="stats-group-title">Output</h3>
					<pre className="run-output">{finished.result.diagnostics.runStdout.trim()}</pre>
				</section>
			)}
		</form>
	);
}
