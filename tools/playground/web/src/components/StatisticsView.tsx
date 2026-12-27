import { useMemo } from 'react';
import type { StatEntry } from '../api';

// Value rendering mirrors CompilationStatistics::formatValue in the engine:
// durations as "X.XX ms", `.bytes` counters in B/KiB/MiB/GiB, plain counters
// with thousands separators, text verbatim.

function isByteKey(key: string): boolean {
	return key.endsWith('.bytes');
}

function formatBytes(bytes: number): string {
	const KiB = 1024;
	const MiB = 1024 * 1024;
	const GiB = 1024 * 1024 * 1024;
	const abs = Math.abs(bytes);
	if (abs >= GiB) {
		return `${(bytes / GiB).toFixed(2)} GiB`;
	}
	if (abs >= MiB) {
		return `${(bytes / MiB).toFixed(2)} MiB`;
	}
	if (abs >= KiB) {
		return `${(bytes / KiB).toFixed(2)} KiB`;
	}
	return `${bytes.toLocaleString('en-US')} B`;
}

function formatValue(entry: StatEntry): string {
	if (entry.type === 'duration' && typeof entry.value === 'number') {
		return `${entry.value.toFixed(2)} ms`;
	}
	if (entry.type === 'counter' && typeof entry.value === 'number') {
		return isByteKey(entry.key) ? formatBytes(entry.value) : entry.value.toLocaleString('en-US');
	}
	return String(entry.value).trimEnd();
}

/** The passes report their decisions as text, one line each. */
function isMultiline(entry: StatEntry): boolean {
	return entry.type === 'text' && String(entry.value).includes('\n');
}

/** Whether a difference between two compiles says something: timings and the id of the unit always differ. */
function isComparable(entry: StatEntry): boolean {
	return entry.type !== 'duration' && entry.key !== 'compilation.unitId';
}

interface StatGroup {
	name: string;
	entries: Array<StatEntry & { subkey: string }>;
}

/** The statistics of another compile to show next to these, and the names of the two. */
export interface StatisticsBaseline {
	statistics: StatEntry[];
	label: string;
	currentLabel: string;
}

/** All keys of both, in the order of `statistics`; a key that only `baseline` has goes behind the group it is in. */
function mergedEntries(statistics: StatEntry[], baseline: StatEntry[]): StatEntry[] {
	const known = new Set(statistics.map((entry) => entry.key));
	return [...statistics, ...baseline.filter((entry) => !known.has(entry.key))];
}

function StatisticsValue({ entry }: { entry: StatEntry | undefined }) {
	if (!entry) {
		return <td className="stats-value">–</td>;
	}
	return <td className={isMultiline(entry) ? 'stats-value stats-text' : 'stats-value'}>{formatValue(entry)}</td>;
}

/**
 * Grouped read-only table of the engine's compilation statistics. Groups are
 * the key prefix before the first dot (matching formatReport's layout), in
 * insertion order; `total*` subkeys sort first within a group. With a
 * baseline, a second column has its values and rows that differ stand out.
 */
export function StatisticsView({ statistics, baseline }: { statistics: StatEntry[]; baseline?: StatisticsBaseline }) {
	const current = useMemo(() => new Map(statistics.map((entry) => [entry.key, entry])), [statistics]);
	const pinned = useMemo(() => new Map((baseline?.statistics ?? []).map((entry) => [entry.key, entry])), [baseline]);
	const groups = useMemo(() => {
		const byName = new Map<string, StatGroup>();
		const ordered: StatGroup[] = [];
		for (const entry of mergedEntries(statistics, baseline?.statistics ?? [])) {
			const dot = entry.key.indexOf('.');
			const name = dot === -1 ? 'general' : entry.key.slice(0, dot);
			const subkey = dot === -1 ? entry.key : entry.key.slice(dot + 1);
			let group = byName.get(name);
			if (!group) {
				group = { name, entries: [] };
				byName.set(name, group);
				ordered.push(group);
			}
			group.entries.push({ ...entry, subkey });
		}
		for (const group of ordered) {
			const isTotal = (s: string) => s === 'totalMs' || s === 'total.ms' || s === 'total';
			group.entries.sort((a, b) => Number(isTotal(b.subkey)) - Number(isTotal(a.subkey)));
		}
		return ordered;
	}, [statistics, baseline]);

	if (groups.length === 0) {
		return <div className="stats-empty">No statistics were recorded for this compile.</div>;
	}

	return (
		<div className="stats-view">
			{groups.map((group) => (
				<section key={group.name} className="stats-group">
					<h3 className="stats-group-title">{group.name}</h3>
					<table className="stats-table">
						{baseline && (
							<thead>
								<tr>
									<th />
									<th>{baseline.label}</th>
									<th>{baseline.currentLabel}</th>
								</tr>
							</thead>
						)}
						<tbody>
							{group.entries.map((entry) => (
								<tr
									key={entry.key}
									className={baseline && isComparable(entry) && pinned.get(entry.key)?.value !== current.get(entry.key)?.value ? 'stats-changed' : undefined}
								>
									<td className="stats-key" title={entry.key}>
										{entry.subkey}
									</td>
									{baseline && <StatisticsValue entry={pinned.get(entry.key)} />}
									<StatisticsValue entry={current.get(entry.key)} />
								</tr>
							))}
						</tbody>
					</table>
				</section>
			))}
		</div>
	);
}
