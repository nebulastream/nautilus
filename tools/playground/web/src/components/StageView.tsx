import { useMemo, useState } from 'react';
import { Badge, Button, CopyButton, Group, SegmentedControl, Select, Switch, Text } from '@mantine/core';
import type { Stage } from '../api';
import { linkedStage } from '../lib/sourceLines';
import { DiffEditor } from './DiffEditor';
import { Editor, type LineLinks } from './Editor';
import { GraphView } from './GraphView';

/** Another compile to show next to this one. */
export interface Baseline {
	label: string;
	currentLabel: string;
	stages: Stage[];
	/** Whether both compiles are of the source in the editor, so that both sides link to it. */
	sameSource: boolean;
}

interface StageViewProps {
	stage: Stage;
	stages: Stage[];
	/** The links to the source editor; none while they are off or the source is another one. */
	linksFor: (stage: Stage) => LineLinks | undefined;
	linking: { available: boolean; enabled: boolean; onChange: (enabled: boolean) => void };
	baseline?: Baseline;
}

/** The stage of the other compile that corresponds best: the same one, or the last of the same phase. */
function counterpartOf(stage: Stage, others: Stage[]): Stage | undefined {
	return (
		others.find((other) => other.key === stage.key) ??
		others.filter((other) => other.phase === stage.phase).at(-1) ??
		others.filter((other) => other.lang === stage.lang).at(-1) ??
		others[0]
	);
}

export function StageView({ stage, stages, linksFor, linking, baseline }: StageViewProps) {
	const [showDiff, setShowDiff] = useState(true);
	// Shared across stage switches (the component stays mounted), so flipping
	// to CFG and stepping through passes keeps showing graphs.
	const [irView, setIrView] = useState<'text' | 'cfg'>('text');
	/** The stage of the baseline that was picked for each stage. */
	const [picked, setPicked] = useState<Record<string, string>>({});
	const isInput = stage.phase === 'input';
	const isIr = stage.lang === 'nautilus-ir';
	// the text of the input is what the editor shows
	const showCfg = isIr && (irView === 'cfg' || isInput);

	const otherStages = useMemo(() => (baseline?.stages ?? []).filter((s) => s.phase !== 'graph'), [baseline]);
	const other = isInput
		? undefined
		: (otherStages.find((s) => s.key === picked[stage.key]) ?? counterpartOf(stage, otherStages));

	// The module a pass stage changed: the nearest NIR stage before it. The
	// stages are sorted, and those of the passes share one order number.
	const previousIr = useMemo(() => {
		if (stage.phase !== 'pass') {
			return null;
		}
		return stages.slice(0, stages.indexOf(stage)).filter((s) => s.lang === 'nautilus-ir').at(-1) ?? null;
	}, [stage, stages]);

	const { text, linked } = linkedStage(stage);
	const original = other ?? previousIr;
	const canDiff = original !== null && original.lang === stage.lang;
	const showDiffView = canDiff && showDiff && !showCfg;
	const otherLinks = other && baseline?.sameSource ? linksFor(other) : undefined;

	return (
		<div className="stage-body">
			<Group className="stage-toolbar" gap="md" px="md" py={6} wrap="wrap">
				{isIr && !isInput && (
					<SegmentedControl
						size="xs"
						value={irView}
						onChange={(value) => setIrView(value as 'text' | 'cfg')}
						data={[
							{ value: 'text', label: 'Text' },
							{ value: 'cfg', label: 'CFG' },
						]}
					/>
				)}
				{isInput && (
					<Text size="xs" c="dimmed">
						The module in the editor. Compile to see what the pipeline makes of it.
					</Text>
				)}
				{other && baseline && (
					<Group gap={6} wrap="nowrap">
						<Text size="xs" c="dimmed">
							Compare with
						</Text>
						<Select
							aria-label="Stage of the pinned result"
							size="xs"
							w={200}
							value={other.key}
							data={otherStages.map((s) => ({ value: s.key, label: s.title }))}
							onChange={(value) => value && setPicked({ ...picked, [stage.key]: value })}
							comboboxProps={{ shadow: 'md' }}
							allowDeselect={false}
						/>
					</Group>
				)}
				{stage.phase === 'pass' && !other && (
					<Badge
						variant="light"
						color="gray"
						radius="xl"
						style={{ textTransform: 'none', fontWeight: 500 }}
						title="A pass has one dump per round in which it changed the module"
					>
						module after this pass
					</Badge>
				)}
				{canDiff && !showCfg && (
					<Switch
						size="xs"
						label={other ? 'Show changes' : `Show changes vs. ${original.title}`}
						checked={showDiff}
						onChange={(e) => setShowDiff(e.currentTarget.checked)}
					/>
				)}
				{linked && linking.available && !showCfg && !showDiffView && (
					<Switch
						size="xs"
						label="Link to source"
						title="Colors the lines like the C++ they come from. Click a line to jump to its counterpart."
						checked={linking.enabled}
						onChange={(e) => linking.onChange(e.currentTarget.checked)}
					/>
				)}
				{stage.truncated && (
					<Badge variant="light" color="yellow" radius="xl" style={{ textTransform: 'none', fontWeight: 500 }}>
						output truncated at 2 MB
					</Badge>
				)}
				<div style={{ flex: 1 }} />
				{!isInput && (
					<CopyButton value={text} timeout={1500}>
						{({ copied, copy }) => (
							<Button size="compact-xs" variant="default" onClick={copy}>
								{copied ? 'Copied ✓' : 'Copy'}
							</Button>
						)}
					</CopyButton>
				)}
			</Group>
			{other && baseline && (
				<div className="compare-headings">
					<span title={baseline.label}>{baseline.label}</span>
					<span title={baseline.currentLabel}>{baseline.currentLabel}</span>
				</div>
			)}
			{showDiffView ? (
				<DiffEditor original={linkedStage(original).text} modified={text} language={stage.lang} sideBySide={other !== undefined} />
			) : other ? (
				<div className="compare-panes">
					{[other, stage].map((side, index) => (
						<div key={index} className="compare-pane">
							{showCfg && side.lang === 'nautilus-ir' ? (
								<GraphView stage={side} />
							) : (
								<Editor
									value={linkedStage(side).text}
									language={side.lang}
									readOnly
									links={index === 0 ? otherLinks : linksFor(side)}
								/>
							)}
						</div>
					))}
				</div>
			) : showCfg ? (
				<GraphView stage={stage} />
			) : (
				<Editor value={text} language={stage.lang} readOnly links={linksFor(stage)} />
			)}
		</div>
	);
}
