import type { ReactNode } from 'react';
import type { Stage } from '../api';

interface StageTabsProps {
	stages: Stage[];
	/** The tabs that show something other than a stage. */
	extraTabs: Array<{ key: string; title: string }>;
	activeKey: string;
	onSelect: (key: string) => void;
	/** What else belongs into the bar, at its end. */
	children?: ReactNode;
}

const PHASE_LABELS: Record<string, string> = {
	input: 'Input',
	frontend: 'Pipeline',
	pass: 'Optimization passes',
	backend: 'Backend',
	other: 'Other',
};

/**
 * Pipeline stepper: stages grouped by phase in pipeline order, after
 * the tabs about the whole compile. The engine's own graph/mermaid dumps are hidden —
 * every NIR stage offers its own Text|CFG toggle instead.
 */
export function StageTabs({ stages, extraTabs, activeKey, onSelect, children }: StageTabsProps) {
	const groups = new Map<string, Stage[]>();
	for (const stage of stages) {
		if (stage.phase === 'graph') {
			continue;
		}
		const list = groups.get(stage.phase) ?? [];
		list.push(stage);
		groups.set(stage.phase, list);
	}

	return (
		<nav className="stage-tabs">
			{extraTabs.length > 0 && (
				<div className="stage-group">
					<span className="stage-group-label">Compilation</span>
					{extraTabs.map(({ key, title }) => (
						<button key={key} className={key === activeKey ? 'stage-tab active' : 'stage-tab'} onClick={() => onSelect(key)}>
							{title}
						</button>
					))}
				</div>
			)}
			{[...groups.entries()].map(([phase, phaseStages]) => (
				<div key={phase} className="stage-group">
					<span className="stage-group-label">{PHASE_LABELS[phase] ?? phase}</span>
					{phaseStages.map((stage) => (
						<button
							key={stage.key}
							className={stage.key === activeKey ? 'stage-tab active' : 'stage-tab'}
							title={stage.title}
							onClick={() => onSelect(stage.key)}
						>
							{stage.title}
						</button>
					))}
				</div>
			))}
			{children}
		</nav>
	);
}
