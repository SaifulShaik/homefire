import { type KeyboardEvent, memo, useRef, useState } from 'react';
import { addressOf } from '../address.ts';
import type { ChatSummary } from '../engine/api.ts';
import { chats } from '../store.ts';
import { type Light, Window } from '../parts/drawings.tsx';
import { Icon } from '../parts/icons.tsx';
import { useReturnFocus } from '../parts/useReturnFocus.ts';
import type { Excerpt } from './search.ts';

interface Props {
  chat: ChatSummary;
  isOpen: boolean;
  light: Light;
  excerpt: Excerpt | null;
  onPick: () => void;
  onDelete: (chat: ChatSummary) => void;
  onProblem: (message: string) => void;
}

const button = 'grid size-9 place-items-center rounded-[2px] hover:bg-groove max-md:size-11';

// One chat. Its buttons only show up for the open chat and under the mouse, so that the titles have room.
export const Row = memo(function Row({ chat, isOpen, light, excerpt, onPick, onDelete, onProblem }: Props) {
  const [renaming, setRenaming] = useState(false);
  const renameButton = useReturnFocus(renaming);
  if (renaming) return <li><Rename chat={chat} light={light} onClose={() => setRenaming(false)} onProblem={onProblem} /></li>;
  return (
    <li className="group flex items-center">
      <a href={addressOf(chat.id)} title={chat.title} aria-current={isOpen ? 'page' : undefined} onClick={onPick}
        className={`flex min-h-11 min-w-0 flex-1 items-center gap-3 py-1 ${isOpen ? 'font-bold' : ''}`}>
        <Window light={light} />
        <span className="min-w-0 flex-1">
          <span className={`decoration-2 underline-offset-4 group-hover:underline ${isOpen ? 'line-clamp-2 leading-snug wrap-anywhere' : 'block truncate'}`}>{chat.title}</span>
          {excerpt && (
            <span className="line-clamp-2 text-sm font-medium text-soft-on-wall wrap-anywhere">
              {excerpt.before}<mark className="bg-lamp text-on-lamp">{excerpt.match}</mark>{excerpt.after}
            </span>
          )}
        </span>
      </a>
      <span className={`-mr-2 shrink-0 ${isOpen ? 'flex' : 'hidden group-hover:flex'}`}>
        <button ref={renameButton} type="button" className={button} aria-label={`Rename ${chat.title}`} title="Rename" onClick={() => setRenaming(true)}><Icon name="edit" /></button>
        <button type="button" className={button} aria-label={`Delete ${chat.title}`} title="Delete" onClick={() => onDelete(chat)}><Icon name="delete" /></button>
      </span>
    </li>
  );
});

function Rename({ chat, light, onClose, onProblem }: { chat: ChatSummary; light: Light; onClose: () => void; onProblem: (message: string) => void }) {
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
    <label className="flex min-h-11 items-center gap-3">
      <Window light={light} />
      <input value={title} onChange={(event) => setTitle(event.target.value)} onKeyDown={onKey} onBlur={() => close(true)} onFocus={(event) => event.target.select()}
        autoFocus maxLength={60} aria-label="New name of this chat" className="min-w-0 flex-1 rounded-[2px] bg-panel px-2 py-1.5 text-ink" />
    </label>
  );
}
