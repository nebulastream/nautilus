// Entry point: builds a model per dataset, renders the shell (topbar, sidebar)
// and routes between views via the location hash so every state is linkable.
// Each dataset's views live under its route prefix:
//   #/trends/<phase>?w=<workload>&v=<variants>&log=1     tracing benchmark
//   #/run/<sha>       #/runs        #/compare/<baseSha>..<targetSha>
//   #/nes/trends/<phase>?w=<measurement>&hide=<configurations>&log=1
//   #/nes/run/<sha>   #/nes/runs    #/nes/compare/<baseSha>..<targetSha>
//   #/nes/passes?run=<sha>&hide=<configurations>&ms=1
// The histories of nautilus-0.4 have the same views under #/0.4/ and #/nes-0.4/.

import { buildModel, TRACING_SCHEME, TRACING_04_SCHEME, NES_SCHEME, NES_04_SCHEME } from './model.js';
import { renderTrends } from './views/trends.js';
import { renderRun, renderRunList } from './views/run.js';
import { renderCompare } from './views/compare.js';
import { renderPasses } from './views/passes.js';

const content = document.getElementById('content');
const sidebar = document.getElementById('sidebar');

// github-action-benchmark publishes the other datasets next to this page's
// directory: the tracing benchmark of nautilus-0.4 in dev/bench-0.4, and the
// NebulaStream benchmark (.github/nebulastream) of both branches. Each data.js
// assigns the same global as ours, so they are fetched and parsed rather than
// loaded as scripts. The second location is the local copy fetch-data.sh writes.
const DATASETS = [
	{ scheme: TRACING_04_SCHEME, urls: ['../bench-0.4/data.js', './data-0.4.js'] },
	{ scheme: NES_SCHEME, urls: ['../nebulastream/data.js', './nebulastream-data.js'] },
	{ scheme: NES_04_SCHEME, urls: ['../nebulastream-0.4/data.js', './nebulastream-data-0.4.js'] },
];

async function loadData(urls) {
	for (const url of urls) {
		try {
			const response = await fetch(url);
			if (!response.ok) {
				continue;
			}
			const text = await response.text();
			return JSON.parse(text.slice(text.indexOf('{'), text.lastIndexOf('}') + 1));
		} catch {
			// Try the next location; a page without this dataset still works.
		}
	}
	return null;
}

function navigate(hash) {
	if (location.hash === hash) {
		route();
	} else {
		location.hash = hash;
	}
}

function showEmptyState(message) {
	content.innerHTML = '';
	const box = document.createElement('div');
	box.className = 'empty-state';
	const h = document.createElement('h2');
	h.textContent = 'No benchmark data';
	box.appendChild(h);
	const p = document.createElement('p');
	p.textContent = message;
	box.appendChild(p);
	const hint = document.createElement('p');
	hint.innerHTML =
		'For local development run <code>./fetch-data.sh</code> next to ' +
		'<code>index.html</code> to grab the published <code>data.js</code>, then reload.';
	box.appendChild(hint);
	content.appendChild(box);
}

// ---- theme toggle (auto → explicit light/dark, persisted) ----
function applyTheme(theme) {
	if (theme === 'light' || theme === 'dark') {
		document.documentElement.dataset.theme = theme;
	} else {
		delete document.documentElement.dataset.theme;
	}
}

function initTheme(onChange) {
	const saved = localStorage.getItem('bench-theme') || 'auto';
	applyTheme(saved);
	const button = document.getElementById('theme-toggle');
	const icons = { auto: '◐ auto', light: '○ light', dark: '● dark' };
	let current = saved;
	button.textContent = icons[current] || icons.auto;
	button.onclick = () => {
		current = current === 'auto' ? 'light' : current === 'light' ? 'dark' : 'auto';
		localStorage.setItem('bench-theme', current);
		applyTheme(current);
		button.textContent = icons[current];
		onChange();
	};
	window.matchMedia('(prefers-color-scheme: dark)').addEventListener('change', onChange);
}

// ---- routing ----
const models = [];

function parseHash() {
	const hash = location.hash.replace(/^#\/?/, '');
	const [path, query] = hash.split('?');
	const params = Object.fromEntries(new URLSearchParams(query || ''));
	let segments = path.split('/').filter(Boolean);
	// The longest matching prefix picks the dataset; the tracing one has none.
	const model = [...models].sort((a, b) => b.prefix.length - a.prefix.length).find((m) => path.startsWith(m.prefix));
	if (!model) {
		return null;
	}
	segments = segments.slice(model.prefix.split('/').filter(Boolean).length);
	if (segments[0] === 'run' && segments[1]) {
		return { model, view: 'run', sha: segments[1] };
	}
	if (segments[0] === 'runs') {
		return { model, view: 'runs' };
	}
	if (segments[0] === 'compare') {
		const [base, target] = (segments[1] || '').split('..');
		return { model, view: 'compare', base, target };
	}
	if (segments[0] === 'trends' && segments[1]) {
		return { model, view: 'trends', phase: segments[1], params };
	}
	if (segments[0] === 'passes' && model.passBreakdown) {
		return { model, view: 'passes', params };
	}
	return null;
}

let cleanup = () => {};

function renderSidebarSection(model, active) {
	const isActive = active.model === model;
	const datasetTitle = document.createElement('div');
	datasetTitle.className = 'nav-dataset';
	datasetTitle.textContent = model.title;
	sidebar.appendChild(datasetTitle);
	const trendsTitle = document.createElement('div');
	trendsTitle.className = 'nav-title';
	trendsTitle.textContent = 'Trends';
	sidebar.appendChild(trendsTitle);
	for (const phase of model.phaseOrder) {
		if (!model.catalog.has(phase)) {
			continue;
		}
		const a = document.createElement('a');
		a.href = `#/${model.prefix}trends/${phase}`;
		a.textContent = model.phaseLabels[phase] || phase;
		if (isActive && active.view === 'trends' && active.phase === phase) {
			a.className = 'active';
		}
		sidebar.appendChild(a);
	}
	if (model.passBreakdown && model.catalog.has('query_compilation')) {
		const breakdownTitle = document.createElement('div');
		breakdownTitle.className = 'nav-title';
		breakdownTitle.textContent = 'Breakdown';
		sidebar.appendChild(breakdownTitle);
		const passesLink = document.createElement('a');
		passesLink.href = `#/${model.prefix}passes`;
		passesLink.textContent = 'Compilation passes';
		if (isActive && active.view === 'passes') {
			passesLink.className = 'active';
		}
		sidebar.appendChild(passesLink);
	}
	const runsTitle = document.createElement('div');
	runsTitle.className = 'nav-title';
	runsTitle.textContent = 'Runs';
	sidebar.appendChild(runsTitle);
	const runsLink = document.createElement('a');
	runsLink.href = `#/${model.prefix}runs`;
	runsLink.textContent = 'All runs';
	if (isActive && (active.view === 'runs' || active.view === 'run')) {
		runsLink.className = 'active';
	}
	sidebar.appendChild(runsLink);
	const compareLink = document.createElement('a');
	compareLink.href = `#/${model.prefix}compare/`;
	compareLink.textContent = 'Compare';
	if (isActive && active.view === 'compare') {
		compareLink.className = 'active';
	}
	sidebar.appendChild(compareLink);
}

function renderSidebar(active) {
	sidebar.innerHTML = '';
	for (const model of models) {
		renderSidebarSection(model, active);
	}
}

function updateMeta(model) {
	document.getElementById('meta-info').textContent =
		`${model.title}: ${model.runs.length} runs · last update ` +
		`${new Date(model.lastUpdate).toISOString().slice(0, 16).replace('T', ' ')} UTC`;
	document.getElementById('repo-link').href = model.repoUrl || '#';
}

function route() {
	cleanup();
	cleanup = () => {};
	const parsed = parseHash();
	if (!parsed) {
		const model = models[0];
		const defaultPhase = model.phaseOrder.find((p) => model.catalog.has(p)) || model.phaseOrder[0];
		location.replace(`#/${model.prefix}trends/${defaultPhase}`);
		return;
	}
	const model = parsed.model;
	renderSidebar(parsed);
	updateMeta(model);
	if (parsed.view === 'trends') {
		cleanup = renderTrends(content, model, parsed.phase, parsed.params, navigate) || (() => {});
	} else if (parsed.view === 'run') {
		cleanup = renderRun(content, model, parsed.sha) || (() => {});
	} else if (parsed.view === 'runs') {
		cleanup = renderRunList(content, model) || (() => {});
	} else if (parsed.view === 'passes') {
		cleanup = renderPasses(content, model, parsed.params, navigate) || (() => {});
	} else if (parsed.view === 'compare') {
		cleanup = renderCompare(content, model, parsed.base, parsed.target, navigate) || (() => {});
	}
	window.scrollTo(0, 0);
}

async function main() {
	const others = await Promise.all(DATASETS.map(({ urls }) => loadData(urls)));
	const loaded = [
		[window.BENCHMARK_DATA, TRACING_SCHEME],
		...DATASETS.map(({ scheme }, i) => [others[i], scheme]),
	];
	for (const [data, scheme] of loaded) {
		const model = data ? buildModel(data, scheme) : null;
		if (model && model.runs.length > 0) {
			models.push(model);
		}
	}
	if (models.length === 0) {
		showEmptyState('No published benchmark runs were found next to this page.');
		return;
	}
	initTheme(route);
	window.addEventListener('hashchange', route);
	route();
}

main();
