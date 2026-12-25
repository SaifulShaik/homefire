import { type KeyboardEvent, memo, useEffect, useRef, useState } from 'react';
import { addressOf } from '../address.ts';
import type { ChatSummary } from '../engine/api.ts';
import { chats } from '../store.ts';
import { Figure, type Light } from '../parts/drawings.tsx';
import { Icon } from '../parts/icons.tsx';
import { useReturnFocus } from '../parts/useReturnFocus.ts';
import type { Excerpt } from './search.ts';

interface Props {
  chat: ChatSummary;
  messages: number;
  isOpen: boolean;
  light: Light;
  excerpt: Excerpt | null;
  onPick: () => void;
  onNear: (chat: string | null) => void;
  onDelete: (chat: ChatSummary) => void;
  onProblem: (message: string) => void;
}

const button = 'grid size-9 place-items-center rounded-full text-soft hover:bg-panel hover:text-ink max-md:size-11';

// One chat. Its buttons only show up for the open chat and under the mouse, so that the titles have room.
export const Row = memo(function Row({ chat, messages, isOpen, light, excerpt, onPick, onNear, onDelete, onProblem }: Props) {
  const [renaming, setRenaming] = useState(false);
  const renameButton = useReturnFocus(renaming);
  const row = useRef<HTMLLIElement>(null);
  // A chat can also be opened in the sky, and then its row may be out of sight.
  useEffect(() => { if (isOpen) row.current?.scrollIntoView({ block: 'nearest' }); }, [isOpen]);
  if (renaming) return <li><Rename chat={chat} messages={messages} light={light} onClose={() => setRenaming(false)} onProblem={onProblem} /></li>;
  return (
    <li ref={row} onPointerEnter={() => onNear(chat.id)} onPointerLeave={() => onNear(null)} className={`group flex scroll-my-7 items-center rounded-xl pr-1 pl-2 ${isOpen ? 'bg-panel/70' : 'hover:bg-panel/45'}`}>
      <a href={addressOf(chat.id)} title={chat.title} aria-current={isOpen ? 'page' : undefined} onClick={onPick}
        className={`flex min-h-11 min-w-0 flex-1 items-center gap-2.5 rounded-xl py-1 ${isOpen ? 'font-semibold' : ''}`}>
        <Figure id={chat.id} messages={messages} light={light} />
        <span className="min-w-0 flex-1">
          <span className={`${isOpen ? 'line-clamp-2 leading-snug wrap-anywhere' : 'block truncate'}`}>{chat.title}</span>
          {excerpt && (
            <span className="line-clamp-2 text-sm font-medium text-soft wrap-anywhere">
              {excerpt.before}<mark className="rounded-[3px] bg-lamp px-0.5 text-on-lamp">{excerpt.match}</mark>{excerpt.after}
            </span>
          )}
        </span>
      </a>
      <span className={`shrink-0 ${isOpen ? 'flex' : 'hidden group-hover:flex'}`}>
        <button ref={renameButton} type="button" className={button} aria-label={`Rename ${chat.title}`} title="Rename" onClick={() => setRenaming(true)}><Icon name="edit" /></button>
        <button type="button" className={button} aria-label={`Delete ${chat.title}`} title="Delete" onClick={() => onDelete(chat)}><Icon name="delete" /></button>
      </span>
    </li>
  );
});

function Rename({ chat, messages, light, onClose, onProblem }: { chat: ChatSummary; messages: number; light: Light; onClose: () => void; onProblem: (message: string) => void }) {
  const [title, setTitle] = useState(chat.title);
  const isDone = useRef(false);  // closing the field also makes it lose the focus, which would save again
  const close = async (save: boolean) => {
    if (isDone.current) return;
    isDone.current = true;
    onClose();
    if (!save || !title.trim() || title.trim() === chat.title) return;
    await chats.rename(chat.id, title.trim()).catch((error: Error) => onProblem(`The chat couldn't be renamed. ${error.message}`));
  };
  const onKey = (event: KeyboardEvent) => {
    if (event.nativeEvent.isComposing || event.keyCode === 229) return;  // see TextField
    if (event.key !== 'Enter' && event.key !== 'Escape') return;
    event.preventDefault();  // or the same Enter would press the button that gets the focus next
    void close(event.key === 'Enter');
  };
  return (
    <label className="flex min-h-11 items-center gap-2.5 px-2">
      <Figure id={chat.id} messages={messages} light={light} />
      <input value={title} onChange={(event) => setTitle(event.target.value)} onKeyDown={onKey} onBlur={() => close(true)} onFocus={(event) => event.target.select()}
        autoFocus maxLength={60} aria-label="New name of this chat" className="min-w-0 flex-1 rounded-lg bg-panel px-2 py-1.5 text-ink" />
    </label>
  );
}
