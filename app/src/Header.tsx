import type { ReactNode } from 'react';
import { type Engine, shortName } from './engine/useEngine.ts';
import { Icon } from './parts/icons.tsx';
import { useTheme } from './parts/theme.ts';

export type Activity = 'waiting' | 'reading' | 'writing' | null;

const states = { connecting: 'Connecting', gone: 'Engine not running', no_model: 'No model yet', loading: 'Loading', failed: "Couldn't be loaded", ready: 'Ready' };
const activities = { waiting: 'Waiting for another chat', reading: 'Reading', writing: 'Writing' };

function IconButton({ label, onClick, children, ...others }: { label: string; onClick: () => void; children: ReactNode; 'aria-expanded'?: boolean; 'aria-controls'?: string; id?: string }) {
  return <button type="button" aria-label={label} title={label} onClick={onClick} className="grid size-11 shrink-0 place-items-center rounded-[3px] hover:bg-panel/40" {...others}>{children}</button>;
}

interface Props {
  engine: Engine;
  activity: Activity;  // in the open chat
  showsHouse: boolean;
  onToggleHouse: () => void;
}

export function Header({ engine, activity, showsHouse, onToggleHouse }: Props) {
  const { theme, switchTheme } = useTheme();
  const works = activity === 'reading' || activity === 'writing';
  return (
    <header className="stars flex items-center gap-3 pt-3 pr-5 pb-2 pl-3.5 max-md:px-2 max-md:pt-2 max-md:pb-1">
      <IconButton id="house-button" label="Chats" aria-expanded={showsHouse} aria-controls="chats" onClick={onToggleHouse}><Icon name="chats" /></IconButton>
      {engine.model && <p className="truncate text-lg font-bold">{shortName(engine.model)}</p>}
      <p role="status" className="flex min-w-0 flex-1 items-center gap-2 text-soft">
        <span aria-hidden="true" className={`size-[11px] shrink-0 rounded-[1px] border-2 border-ink ${works ? 'bg-lamp' : ''}`} />
        <span className="truncate">{activity ? activities[activity] : states[engine.status]}</span>
      </p>
      <IconButton label={theme === 'dark' ? 'Switch to light' : 'Switch to dark'} onClick={switchTheme}><Icon name={theme === 'dark' ? 'sun' : 'moon'} /></IconButton>
    </header>
  );
}
