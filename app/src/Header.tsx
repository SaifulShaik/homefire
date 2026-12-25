import type { ReactNode } from 'react';
import { addressOfPage } from './address.ts';
import { type Engine, shortName } from './engine/useEngine.ts';
import { Icon } from './parts/icons.tsx';
import type { Theme } from './parts/theme.ts';

export type Activity = 'waiting' | 'reading' | 'writing' | null;

const states = { connecting: 'Connecting', gone: 'Engine not running', no_model: 'No model yet', loading: 'Loading', failed: "Couldn't be loaded", ready: 'Ready' };
const activities = { waiting: 'Waiting for another chat', reading: 'Reading', writing: 'Writing' };

function IconButton({ label, onClick, children, ...others }: { label: string; onClick: () => void; children: ReactNode; 'aria-expanded'?: boolean; 'aria-controls'?: string; id?: string }) {
  return <button type="button" aria-label={label} title={label} onClick={onClick} className="grid size-11 shrink-0 place-items-center rounded-full hover:bg-panel/60" {...others}>{children}</button>;
}

interface Props {
  engine: Engine;
  activity: Activity;  // in the open chat
  isDownloading: boolean;
  showsList: boolean;
  onToggleList: () => void;
  theme: Theme;
  onSwitchTheme: () => void;
}

export function Header({ engine, activity, isDownloading, showsList, onToggleList, theme, onSwitchTheme }: Props) {
  const works = activity === 'reading' || activity === 'writing';
  return (
    <header className="pointer-events-none! relative z-1 flex items-center gap-3 pt-3 pr-5 pb-2 pl-3.5 *:pointer-events-auto max-md:px-2 max-md:pt-2 max-md:pb-1">
      <IconButton id="chats-button" label="Chats" aria-expanded={showsList} aria-controls="chats" onClick={onToggleList}><Icon name="chats" /></IconButton>
      {engine.model && <p className="min-w-0 text-lg font-bold"><a href={addressOfPage('models')} title="Change the model" className="flex min-h-11 items-center rounded-xl px-2 -mx-2 hover:bg-panel/60"><span className="truncate">{shortName(engine.model)}</span></a></p>}
      <p role="status" className="flex min-w-0 flex-1 items-center gap-2 text-soft">
        <span aria-hidden="true" className={`size-2.5 shrink-0 rounded-full ${works ? 'animate-breathe bg-ember' : engine.status === 'ready' ? 'bg-ink' : 'border-2 border-ink'}`} />
        <span className="truncate">{activity ? activities[activity] : engine.status === 'no_model' && isDownloading ? 'Downloading a model' : states[engine.status]}</span>
      </p>
      <IconButton label={theme === 'dark' ? 'Switch to light' : 'Switch to dark'} onClick={onSwitchTheme}><Icon name={theme === 'dark' ? 'sun' : 'moon'} /></IconButton>
    </header>
  );
}
