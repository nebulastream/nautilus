import { useState } from 'react';
import { useMediaQuery } from '@mantine/hooks';
import { Anchor, Badge, Button, Checkbox, Divider, FileButton, Group, Popover, SegmentedControl, Select, Text, Tooltip } from '@mantine/core';
import { BACKENDS, type Backend, type CompileOptions, type Example, type SourceInput } from '../api';
import { normalizePassConfig, presetLabel } from '../lib/passes';
import { PassConfigDialog } from './PassConfigDialog';

export type StatusKind = 'ready' | 'working' | 'done' | 'failed';

interface ToolbarProps {
	input: SourceInput;
	onInputChange: (input: SourceInput) => void;
	onOpenFile: (file: File) => void;
	backend: Backend;
	onBackendChange: (backend: Backend) => void;
	options: CompileOptions;
	onOptionsChange: (options: CompileOptions) => void;
	examples: Example[];
	selectedExampleId: string;
	onExampleSelect: (example: Example) => void;
	onCompile: () => void;
	/** Builds the #code= permalink, updates the address bar, returns the URL. */
	makeShareUrl: () => string;
	status: string;
	statusKind: StatusKind;
	statusDetail?: string;
	busy: boolean;
}

export const BACKEND_LABELS: Record<Backend, string> = {
	mlir: 'MLIR (LLVM JIT)',
	cpp: 'C++ source',
	tbc: 'Threaded bytecode',
	asmjit: 'AsmJit',
	cuda: 'CUDA (codegen)',
	metal: 'Metal (codegen)',
};

/** Phone-width selects have no room for the long names. */
const BACKEND_SHORT_LABELS: Record<Backend, string> = {
	mlir: 'MLIR',
	cpp: 'C++',
	tbc: 'Bytecode',
	asmjit: 'AsmJit',
	cuda: 'CUDA',
	metal: 'Metal',
};

export const STATUS_COLORS: Record<StatusKind, string> = {
	ready: 'gray',
	working: 'yellow',
	done: 'nautilus',
	failed: 'red',
};

function ShareButton({ makeShareUrl }: { makeShareUrl: () => string }) {
	const [copied, setCopied] = useState(false);
	return (
		<Button
			className="share-button"
			size="xs"
			variant="default"
			onClick={() => {
				const url = makeShareUrl();
				void navigator.clipboard.writeText(url).then(() => {
					setCopied(true);
					setTimeout(() => setCopied(false), 1800);
				});
			}}
		>
			{copied ? 'Link copied ✓' : 'Share'}
		</Button>
	);
}

/** Stylised nautilus-shell spiral, drawn inline so the page stays self-contained. */
function BrandMark() {
	return (
		<svg viewBox="0 0 32 32" width="24" height="24" aria-hidden="true">
			<circle cx="16" cy="16" r="15" fill="#3cb4a4" opacity="0.14" />
			<path
				d="M16 27 C9.9 27 5 22.1 5 16 C5 9.9 9.9 5 16 5 C20.4 5 24 8.6 24 13 C24 16.9 20.9 20 17 20 C13.7 20 11 17.3 11 14 C11 11.2 13.2 9 16 9"
				fill="none"
				stroke="#2c9486"
				strokeWidth="2.4"
				strokeLinecap="round"
			/>
		</svg>
	);
}

/**
 * Single unified navbar: brand, example + backend pickers, pass options,
 * project links, status, and the compile action all live here — no
 * secondary banners.
 */
export function Toolbar({
	input,
	onInputChange,
	onOpenFile,
	backend,
	onBackendChange,
	options,
	onOptionsChange,
	examples,
	selectedExampleId,
	onExampleSelect,
	onCompile,
	makeShareUrl,
	status,
	statusKind,
	statusDetail,
	busy,
}: ToolbarProps) {
	const selectedExample = examples.find((x) => x.id === selectedExampleId);
	const [passDialogOpen, setPassDialogOpen] = useState(false);
	const isMobile = useMediaQuery('(max-width: 48em)');
	const controlSize = isMobile ? 'sm' : 'xs';
	const mlirPasses = normalizePassConfig(options.mlirPasses);
	const llvmPasses = normalizePassConfig(options.llvmPasses);
	const passesCustomized = mlirPasses.preset !== 'default' || llvmPasses.preset !== 'default';

	const exampleSelect = (
		<Select
			className="example-select"
			aria-label="Example"
			size={controlSize}
			w={{ base: '100%', sm: 210 }}
			value={selectedExampleId || null}
			placeholder="Custom code"
			data={examples.map((x) => ({ value: x.id, label: x.title }))}
			onChange={(id) => {
				const example = examples.find((x) => x.id === id);
				if (example) {
					onExampleSelect(example);
				}
			}}
			comboboxProps={{ shadow: 'md' }}
			allowDeselect={false}
		/>
	);

	return (
		<header className="toolbar">
			<Group gap="lg" wrap="wrap" style={{ width: '100%' }}>
				<Group gap={9} className="tb-brand">
					<BrandMark />
					<Text fw={650} size="md">
						Nautilus{' '}
						<Text span c="dimmed" fw={400}>
							Playground
						</Text>
					</Text>
				</Group>

				<Group gap="xs" className="tb-input" wrap="nowrap">
					<SegmentedControl
						aria-label="Input"
						size="xs"
						value={input}
						onChange={(value) => onInputChange(value as SourceInput)}
						data={[
							{ value: 'cpp', label: 'C++' },
							{ value: 'nir', label: 'NIR' },
						]}
					/>
					{/* The key forgets the last file, so that the same one can be opened again. */}
					<FileButton key={input} accept=".nir,.cpp,.cc,.cxx,.txt" onChange={(file) => file && onOpenFile(file)}>
						{(props) => (
							<Button {...props} size={controlSize} variant="default" title="Open a .nir dump or a C++ file">
								Open…
							</Button>
						)}
					</FileButton>
				</Group>

				<Group gap="xs" className="tb-example" wrap="nowrap">
					<Text size="xs" c="dimmed">
						Example
					</Text>
					{selectedExample?.description ? (
						<Tooltip label={selectedExample.description} maw={360} multiline withArrow disabled={isMobile}>
							{exampleSelect}
						</Tooltip>
					) : (
						exampleSelect
					)}
				</Group>

				<Group gap="xs" className="tb-backend" wrap="nowrap">
					<Text size="xs" c="dimmed">
						Backend
					</Text>
					<Select
						aria-label="Backend"
						size={controlSize}
						w={{ base: '100%', sm: 150 }}
						value={backend}
						data={BACKENDS.map((b) => ({ value: b, label: isMobile ? BACKEND_SHORT_LABELS[b] : BACKEND_LABELS[b] }))}
						onChange={(value) => value && onBackendChange(value as Backend)}
						comboboxProps={{ shadow: 'md' }}
						allowDeselect={false}
					/>
				</Group>

				<Popover position="bottom-start" shadow="md" width={260}>
					<Popover.Target>
						<Button className="tb-passes" size={controlSize} variant="default">
							Passes & debug
						</Button>
					</Popover.Target>
					<Popover.Dropdown>
						<Text size="xs" c="dimmed" mb={8}>
							Opt-in optimization passes
						</Text>
						<Checkbox
							size="xs"
							mb={6}
							label="Inlining"
							checked={options.enableInlining ?? false}
							onChange={(e) => onOptionsChange({ ...options, enableInlining: e.currentTarget.checked })}
						/>
						<Checkbox
							size="xs"
							mb={6}
							label="Loop-invariant code motion"
							checked={options.enableLICM ?? false}
							onChange={(e) => onOptionsChange({ ...options, enableLICM: e.currentTarget.checked })}
						/>
						<Checkbox
							size="xs"
							mb={6}
							label="Strength reduction"
							checked={options.enableStrengthReduction ?? false}
							onChange={(e) => onOptionsChange({ ...options, enableStrengthReduction: e.currentTarget.checked })}
						/>
						<Tooltip
							label="Loop vectorizer of the SIMD plugin (simd.vectorize). MLIR and AsmJit backends only."
							maw={280}
							multiline
							withArrow
							disabled={backend === 'mlir' || backend === 'asmjit'}
						>
							<Checkbox
								size="xs"
								mb={6}
								label="Loop vectorization"
								checked={options.enableVectorization ?? false}
								onChange={(e) => onOptionsChange({ ...options, enableVectorization: e.currentTarget.checked })}
							/>
						</Tooltip>
						<Divider my={8} />
						<Text size="xs" c="dimmed" mb={8}>
							Debug info
						</Text>
						<Tooltip
							label="Emits DWARF debug info (line tables, GDB JIT registration) and clamps the LLVM codegen level to keep it accurate. MLIR backend only."
							maw={280}
							multiline
							withArrow
							disabled={backend === 'mlir'}
						>
							<Checkbox
								size="xs"
								label="Emit DWARF debug info"
								disabled={backend !== 'mlir'}
								checked={options.enableDwarf ?? false}
								onChange={(e) => onOptionsChange({ ...options, enableDwarf: e.currentTarget.checked })}
							/>
						</Tooltip>
					</Popover.Dropdown>
				</Popover>

				<Tooltip
					label={
						backend === 'mlir'
							? `MLIR passes: ${presetLabel(mlirPasses)} · LLVM passes: ${presetLabel(llvmPasses)}`
							: 'Pass selection applies to the MLIR backend'
					}
					withArrow
					disabled={isMobile}
				>
					<Button
						className="tb-passes"
						size={controlSize}
						variant={passesCustomized && backend === 'mlir' ? 'light' : 'default'}
						disabled={backend !== 'mlir'}
						onClick={() => setPassDialogOpen(true)}
					>
						Compiler passes{passesCustomized && backend === 'mlir' ? ' •' : ''}
					</Button>
				</Tooltip>
				<PassConfigDialog
					opened={passDialogOpen}
					onClose={() => setPassDialogOpen(false)}
					options={options}
					onApply={(mlir, llvm) => onOptionsChange({ ...options, mlirPasses: mlir, llvmPasses: llvm })}
				/>

				<div className="tb-spacer" style={{ flex: 1 }} />

				<Group gap="sm" className="tb-actions" wrap="nowrap">
					<Anchor
						href="https://github.com/nebulastream/nautilus"
						target="_blank"
						rel="noreferrer"
						size="xs"
						c="dimmed"
						visibleFrom="sm"
					>
						GitHub
					</Anchor>
					<Anchor
						href="https://dl.acm.org/doi/10.1145/3626246.3653373"
						target="_blank"
						rel="noreferrer"
						size="xs"
						c="dimmed"
						visibleFrom="sm"
					>
						SIGMOD ’24 paper
					</Anchor>
					<Divider orientation="vertical" visibleFrom="sm" />
					<ShareButton makeShareUrl={makeShareUrl} />
					<Tooltip label={statusDetail} disabled={!statusDetail || isMobile} withArrow>
						<Badge
							className={`status-pill status-${statusKind}`}
							variant="light"
							color={STATUS_COLORS[statusKind]}
							size="lg"
							radius="xl"
							style={{ textTransform: 'none', fontWeight: 500 }}
						>
							{status}
						</Badge>
					</Tooltip>
					<Tooltip label="Ctrl/Cmd + Enter" withArrow disabled={isMobile}>
						<Button className="compile-button" size={controlSize} onClick={onCompile} disabled={busy} loading={busy}>
							Compile
						</Button>
					</Tooltip>
				</Group>
			</Group>
		</header>
	);
}
