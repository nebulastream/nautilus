import { useEffect, useRef } from 'react';
import { useMediaQuery } from '@mantine/hooks';
import { monaco, registerLanguages } from '../monaco/languages';

export interface EditorMarker {
	line: number;
	column: number;
	message: string;
	severity: 'error' | 'warning';
}

/** Links the lines of this editor to lines of the C++ source, which the other editor is linked to as well. */
export interface LineLinks {
	/** The source line of each line; undefined for a line without one. */
	lines: Array<number | undefined>;
	/** The color of each source line (`.source-link-<n>`). */
	colors: Map<number, number>;
	/** The source line under the pointer, in either editor. */
	active: number | undefined;
	onHover: (sourceLine: number | undefined) => void;
	/** A click on a line that has a source line. */
	onSelect: (sourceLine: number) => void;
	/** Scrolls to the first line that belongs to `line`, once for every new object. */
	reveal: { line: number } | null;
}

interface EditorProps {
	value: string;
	onChange?: (value: string) => void;
	language: string;
	readOnly?: boolean;
	markers?: EditorMarker[];
	/** Invoked on Ctrl/Cmd+Enter inside the editor. */
	onSubmit?: () => void;
	wordWrap?: boolean;
	links?: LineLinks;
}

/** Thin React wrapper around a bundled Monaco editor instance. */
export function Editor({ value, onChange, language, readOnly = false, markers = [], onSubmit, wordWrap = false, links }: EditorProps) {
	const containerRef = useRef<HTMLDivElement>(null);
	const editorRef = useRef<monaco.editor.IStandaloneCodeEditor | null>(null);
	// On phones: wrap long lines instead of scrolling sideways, and use 16px in
	// the editable editor, because iOS zooms the page into any focused input
	// below that size.
	const isMobile = useMediaQuery('(max-width: 48em)');
	const onChangeRef = useRef(onChange);
	onChangeRef.current = onChange;
	const onSubmitRef = useRef(onSubmit);
	onSubmitRef.current = onSubmit;
	const linksRef = useRef(links);
	linksRef.current = links;
	const decorationsRef = useRef<monaco.editor.IEditorDecorationsCollection | null>(null);

	useEffect(() => {
		registerLanguages();
		const editor = monaco.editor.create(containerRef.current!, {
			value,
			language,
			readOnly,
			automaticLayout: true,
			minimap: { enabled: false },
			scrollBeyondLastLine: false,
			fontSize: 13,
			tabSize: 4,
			renderWhitespace: 'none',
			wordWrap: wordWrap ? 'on' : 'off',
		});
		editor.onDidChangeModelContent(() => {
			onChangeRef.current?.(editor.getValue());
		});
		editor.addCommand(monaco.KeyMod.CtrlCmd | monaco.KeyCode.Enter, () => {
			onSubmitRef.current?.();
		});
		const sourceLineAt = (event: monaco.editor.IEditorMouseEvent) => {
			const line = event.target.position?.lineNumber;
			return line === undefined ? undefined : linksRef.current?.lines[line - 1];
		};
		editor.onMouseMove((event) => linksRef.current?.onHover(sourceLineAt(event)));
		editor.onMouseLeave(() => linksRef.current?.onHover(undefined));
		editor.onMouseUp((event) => {
			const line = sourceLineAt(event);
			// not the end of a selection
			if (line !== undefined && editor.getSelection()?.isEmpty()) {
				linksRef.current?.onSelect(line);
			}
		});
		decorationsRef.current = editor.createDecorationsCollection();
		editorRef.current = editor;
		return () => {
			editor.dispose();
			editorRef.current = null;
		};
		// The editor instance is created once; value/language/markers are
		// synchronized by the effects below.
		// eslint-disable-next-line react-hooks/exhaustive-deps
	}, []);

	useEffect(() => {
		const editor = editorRef.current;
		if (editor && editor.getValue() !== value) {
			editor.setValue(value);
		}
	}, [value]);

	useEffect(() => {
		editorRef.current?.updateOptions({
			fontSize: isMobile && !readOnly ? 16 : 13,
			wordWrap: wordWrap || isMobile ? 'on' : 'off',
		});
	}, [isMobile, readOnly, wordWrap]);

	useEffect(() => {
		const model = editorRef.current?.getModel();
		if (model) {
			monaco.editor.setModelLanguage(model, language);
		}
	}, [language]);

	useEffect(() => {
		const model = editorRef.current?.getModel();
		if (!model) {
			return;
		}
		monaco.editor.setModelMarkers(
			model,
			'playground',
			markers.map((m) => ({
				startLineNumber: m.line,
				startColumn: m.column,
				endLineNumber: m.line,
				endColumn: m.column + 1,
				message: m.message,
				severity: m.severity === 'error' ? monaco.MarkerSeverity.Error : monaco.MarkerSeverity.Warning,
			})),
		);
	}, [markers]);

	useEffect(() => {
		decorationsRef.current?.set(
			(links?.lines ?? []).flatMap((sourceLine, index) => {
				const color = sourceLine === undefined ? undefined : links?.colors.get(sourceLine);
				if (color === undefined) {
					return [];
				}
				const active = sourceLine === links?.active ? ' source-link-active' : '';
				return [{
					range: new monaco.Range(index + 1, 1, index + 1, 1),
					options: { isWholeLine: true, className: `source-link-${color}${active}` },
				}];
			}),
		);
		// `value` because new text drops the decorations
	}, [links?.lines, links?.colors, links?.active, value]);

	useEffect(() => {
		const line = links?.reveal ? links.lines.indexOf(links.reveal.line) + 1 : 0;
		if (line > 0) {
			editorRef.current?.revealLineInCenterIfOutsideViewport(line);
		}
		// Only a new request scrolls, not another table of lines.
		// eslint-disable-next-line react-hooks/exhaustive-deps
	}, [links?.reveal]);

	return <div ref={containerRef} className="editor-container" />;
}
