import { useEffect, useMemo, useState } from 'react';
import { useMediaQuery } from '@mantine/hooks';
import { ActionIcon, Button, Code, Group, Modal, ScrollArea, SegmentedControl, Select, Stack, Tabs, Text, TextInput } from '@mantine/core';
import {
	DEFAULT_PASS_CONFIG,
	LLVM_PASSES,
	MLIR_PASSES,
	MLIR_NO_PASSES,
	MLIR_PRESET_PASSES,
	PASS_PRESETS,
	llvmPipelineFor,
	mlirPipelineFor,
	normalizePassConfig,
	pipelineProblem,
	type PassConfig,
	type PassInfo,
	type PassPreset,
} from '../lib/passes';
import type { CompileOptions } from '../api';

interface PassConfigDialogProps {
	opened: boolean;
	onClose: () => void;
	options: CompileOptions;
	onApply: (mlirPasses: PassConfig, llvmPasses: PassConfig) => void;
}

const PRESET_LABELS: Record<PassPreset, string> = {
	default: 'Default',
	O0: 'O0',
	O1: 'O1',
	O2: 'O2',
	O3: 'O3',
	custom: 'Custom',
};

interface PipelineEditorProps {
	title: string;
	defaultHint: string;
	catalog: PassInfo[];
	config: PassConfig;
	onChange: (config: PassConfig) => void;
	pipeline: string | undefined;
	/** Shell-style command that reproduces the pipeline, shown under the preview. */
	command: (pipeline: string) => string;
	/** Pass lists the O-levels stand for; when known, "Custom" starts from the chosen level. */
	presetPasses?: Record<string, string[]>;
	presetNote: string;
}

function PipelineEditor({ title, defaultHint, catalog, config, onChange, pipeline, command, presetPasses, presetNote }: PipelineEditorProps) {
	const byId = useMemo(() => new Map(catalog.map((p) => [p.id, p])), [catalog]);
	const [adding, setAdding] = useState<string | null>(null);
	const rawProblem = config.raw ? pipelineProblem(config.raw) : null;

	const groups = useMemo(() => {
		const order: string[] = [];
		const members = new Map<string, { value: string; label: string }[]>();
		for (const pass of catalog) {
			if (!members.has(pass.group)) {
				members.set(pass.group, []);
				order.push(pass.group);
			}
			members.get(pass.group)!.push({ value: pass.id, label: pass.id });
		}
		return order.map((group) => ({ group, items: members.get(group)! }));
	}, [catalog]);

	const setPreset = (preset: PassPreset) => {
		if (preset === 'custom' && config.preset !== 'custom' && config.preset !== 'default' && presetPasses?.[config.preset]) {
			// Continue from what the chosen level runs.
			onChange({ preset, passes: [...presetPasses[config.preset]], raw: '' });
		} else {
			onChange({ ...config, preset });
		}
	};
	const update = (passes: string[]) => onChange({ ...config, passes });
	const move = (index: number, delta: number) => {
		const target = index + delta;
		if (target < 0 || target >= config.passes.length) {
			return;
		}
		const next = [...config.passes];
		[next[index], next[target]] = [next[target], next[index]];
		update(next);
	};

	return (
		<Stack gap="sm" pt="sm">
			<Group gap="sm" align="center">
				<Text size="sm" fw={600}>
					{title}
				</Text>
				<SegmentedControl
					size="xs"
					value={config.preset}
					data={PASS_PRESETS.map((p) => ({ value: p, label: PRESET_LABELS[p] }))}
					onChange={(value) => setPreset(value as PassPreset)}
				/>
			</Group>
			<Text size="xs" c="dimmed">
				{config.preset === 'default' ? defaultHint : config.preset === 'custom' ? 'Pick the passes and their order.' : presetNote}
			</Text>

			{config.preset === 'custom' && (
				<>
					<ScrollArea.Autosize mah={220} type="auto">
						<Stack gap={4}>
							{config.passes.length === 0 && (
								<Text size="xs" c="dimmed">
									No pass selected: nothing runs.
								</Text>
							)}
							{config.passes.map((id, index) => (
								<Group key={`${id}-${index}`} gap="xs" wrap="nowrap" justify="space-between">
									<Group gap="xs" wrap="nowrap" style={{ minWidth: 0 }}>
										<Text size="xs" c="dimmed" w={20} ta="right">
											{index + 1}
										</Text>
										<div style={{ minWidth: 0 }}>
											<Text size="sm" ff="monospace">
												{id}
											</Text>
											<Text size="xs" c="dimmed" lineClamp={1}>
												{byId.get(id)?.description ?? 'Unknown pass'}
											</Text>
										</div>
									</Group>
									<Group gap={2} wrap="nowrap">
										<ActionIcon size="sm" variant="subtle" aria-label="Move up" disabled={index === 0} onClick={() => move(index, -1)}>
											↑
										</ActionIcon>
										<ActionIcon
											size="sm"
											variant="subtle"
											aria-label="Move down"
											disabled={index === config.passes.length - 1}
											onClick={() => move(index, 1)}
										>
											↓
										</ActionIcon>
										<ActionIcon
											size="sm"
											variant="subtle"
											color="red"
											aria-label="Remove"
											onClick={() => update(config.passes.filter((_, i) => i !== index))}
										>
											✕
										</ActionIcon>
									</Group>
								</Group>
							))}
						</Stack>
					</ScrollArea.Autosize>
					<Select
						size="xs"
						placeholder="Add a pass…"
						searchable
						data={groups}
						value={adding}
						onChange={(id) => {
							if (id) {
								update([...config.passes, id]);
							}
							setAdding(null);
						}}
						comboboxProps={{ shadow: 'md', withinPortal: true }}
						nothingFoundMessage="No such pass in the list. Use the text field below for any other."
						renderOption={({ option }) => (
							<div>
								<Text size="sm" ff="monospace">
									{option.value}
								</Text>
								<Text size="xs" c="dimmed">
									{byId.get(option.value)?.description}
								</Text>
							</div>
						)}
					/>
					<TextInput
						size="xs"
						label="Pipeline text (optional)"
						description="Replaces the list above when filled in. Any pass the engine knows, with its options."
						placeholder={title.startsWith('LLVM') ? 'function(sroa,instcombine<max-iterations=2>)' : 'canonicalize,cse'}
						value={config.raw}
						error={rawProblem}
						onChange={(e) => onChange({ ...config, raw: e.currentTarget.value })}
						styles={{ input: { fontFamily: 'var(--mantine-font-family-monospace)' } }}
					/>
				</>
			)}

			<div>
				<Text size="xs" c="dimmed" mb={2}>
					Resulting pipeline
				</Text>
				<Code block style={{ whiteSpace: 'pre-wrap', wordBreak: 'break-all' }}>
					{pipeline ?? '(engine default)'}
				</Code>
				{pipeline && (
					<Text size="xs" c="dimmed" mt={4} ff="monospace" style={{ wordBreak: 'break-all' }}>
						{command(pipeline)}
					</Text>
				)}
			</div>
		</Stack>
	);
}

/**
 * Pass selection for the MLIR backend: one tab for the MLIR passes that run
 * before the lowering to the LLVM dialect, one for the LLVM passes. Each takes
 * a preset (O-level) or an ordered list of single passes.
 */
export function PassConfigDialog({ opened, onClose, options, onApply }: PassConfigDialogProps) {
	const isMobile = useMediaQuery('(max-width: 48em)');
	const [mlirPasses, setMlirPasses] = useState<PassConfig>(DEFAULT_PASS_CONFIG);
	const [llvmPasses, setLlvmPasses] = useState<PassConfig>(DEFAULT_PASS_CONFIG);

	// Start from what is applied each time the dialog opens; Cancel drops edits.
	useEffect(() => {
		if (opened) {
			setMlirPasses(normalizePassConfig(options.mlirPasses));
			setLlvmPasses(normalizePassConfig(options.llvmPasses));
		}
	}, [opened, options.mlirPasses, options.llvmPasses]);

	const invalid = (config: PassConfig) => config.preset === 'custom' && config.raw !== '' && pipelineProblem(config.raw) !== null;

	return (
		<Modal opened={opened} onClose={onClose} title="Compiler passes (MLIR backend)" size="lg" fullScreen={isMobile} centered>
			<Text size="xs" c="dimmed">
				The MLIR pipeline runs on the MLIR module before it is lowered to the LLVM dialect; the LLVM pipeline then optimizes the
				resulting LLVM IR. The stages tab shows the result after each of them.
			</Text>
			<Tabs defaultValue="llvm" mt="xs">
				<Tabs.List>
					<Tabs.Tab value="llvm">LLVM passes</Tabs.Tab>
					<Tabs.Tab value="mlir">MLIR passes</Tabs.Tab>
				</Tabs.List>
				<Tabs.Panel value="llvm">
					<PipelineEditor
						title="LLVM pipeline"
						defaultHint="The engine default: -O3."
						presetNote="LLVM's standard pipeline for this level (default<On>)."
						catalog={LLVM_PASSES}
						config={llvmPasses}
						onChange={setLlvmPasses}
						pipeline={llvmPipelineFor(llvmPasses)}
						command={(pipeline) => `opt -passes='${pipeline}'`}
					/>
				</Tabs.Panel>
				<Tabs.Panel value="mlir">
					<PipelineEditor
						title="MLIR pipeline"
						defaultHint="The engine default: the canonicalizer (LLVM inlines)."
						presetNote="O0 runs no pass; higher levels add canonicalization, CSE, constant propagation and dead-symbol removal."
						catalog={MLIR_PASSES}
						config={mlirPasses}
						onChange={setMlirPasses}
						pipeline={mlirPipelineFor(mlirPasses)}
						command={(pipeline) =>
							pipeline === MLIR_NO_PASSES ? 'no optimization pass; only the lowering runs' : `mlir-opt --pass-pipeline='builtin.module(${pipeline})'`
						}
						presetPasses={MLIR_PRESET_PASSES}
					/>
				</Tabs.Panel>
			</Tabs>
			<Group justify="space-between" mt="md">
				<Button
					size="xs"
					variant="subtle"
					color="gray"
					onClick={() => {
						setMlirPasses(DEFAULT_PASS_CONFIG);
						setLlvmPasses(DEFAULT_PASS_CONFIG);
					}}
				>
					Reset to defaults
				</Button>
				<Group gap="xs">
					<Button size="xs" variant="default" onClick={onClose}>
						Cancel
					</Button>
					<Button
						size="xs"
						disabled={invalid(mlirPasses) || invalid(llvmPasses)}
						onClick={() => {
							onApply(mlirPasses, llvmPasses);
							onClose();
						}}
					>
						Apply
					</Button>
				</Group>
			</Group>
		</Modal>
	);
}
