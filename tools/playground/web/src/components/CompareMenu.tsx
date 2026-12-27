import { Button, Menu } from '@mantine/core';
import { BACKENDS, type Backend } from '../api';
import { BACKEND_LABELS } from './Toolbar';

interface CompareMenuProps {
	/** The backend of the result that is shown. */
	backend: Backend;
	busy: boolean;
	pinned: boolean;
	onPin: () => void;
	onUnpin: () => void;
	/** Pins the result and compiles the source for another backend. */
	onCompareWith: (backend: Backend) => void;
}

export function CompareMenu({ backend, busy, pinned, onPin, onUnpin, onCompareWith }: CompareMenuProps) {
	return (
		<Menu position="bottom-end" shadow="md" width={250}>
			<Menu.Target>
				<Button className="compare-button" size="compact-sm" variant="default">
					Compare
				</Button>
			</Menu.Target>
			<Menu.Dropdown>
				<Menu.Item onClick={onPin}>Pin this result</Menu.Item>
				{pinned && <Menu.Item onClick={onUnpin}>Unpin</Menu.Item>}
				<Menu.Divider />
				<Menu.Label>Pin, then compile for</Menu.Label>
				{BACKENDS.filter((b) => b !== backend).map((b) => (
					<Menu.Item key={b} disabled={busy} onClick={() => onCompareWith(b)}>
						{BACKEND_LABELS[b]}
					</Menu.Item>
				))}
			</Menu.Dropdown>
		</Menu>
	);
}
