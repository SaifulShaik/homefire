import { memo, useEffect, useMemo, useState } from 'react';
import { addressOf } from '../address.ts';
import type { State } from '../chat/chats.ts';
import type { ChatSummary } from '../engine/api.ts';
import { chats } from '../store.ts';
import { Roof } from '../parts/drawings.tsx';
import { Icon } from '../parts/icons.tsx';
import { floorsOf } from './days.ts';
import { DeleteDialog } from './DeleteDialog.tsx';
import { Row } from './Row.tsx';
import { search } from './search.ts';

interface Props {
  state: State;
  open: string | null;
  isShown: boolean;
  onNew: () => void;
  onPick: () => void;
  onProblem: (message: string) => void;
}

// The house: every chat is a window of it.
export const Sidebar = memo(function Sidebar({ state: { list, unreadable, conversations, texts }, open, isShown, onNew, onPick, onProblem }: Props) {
  const [query, setQuery] = useState('');
  const [deleting, setDeleting] = useState<ChatSummary | null>(null);
  const isSearching = query.trim() !== '';
  useEffect(() => { if (isSearching) void chats.loadTexts(); }, [isSearching, list]);
  const found = useMemo(() => (isSearching && list ? search(list, texts, query) : null), [isSearching, list, texts, query]);

  const shown = found ? list!.filter(({ id }) => found.has(id)) : list ?? [];
  const isWorking = Object.values(conversations).some(({ writing }) => writing);
  return (
    <aside id="chats" aria-label="Chats" hidden={!isShown}
      className="flex w-74 shrink-0 flex-col pt-[18px] text-on-wall [--focus-offset:-3px] [--focus:var(--color-lamp)] max-md:fixed max-md:inset-y-0 max-md:left-0 max-md:z-10 max-md:w-[min(310px,84vw)] max-md:bg-linear-to-b max-md:from-sky max-md:to-horizon">
      <Roof smoking={isWorking} />
      <div className="wall mx-3.5 flex min-h-0 flex-1 flex-col">
        <p className="pb-3.5 text-center text-[25px]/[1.2] font-bold">Homefire</p>
        <a href={addressOf(null)} onClick={onNew} className="flex min-h-12 items-center gap-2.5 px-3.5 font-semibold decoration-2 underline-offset-4 hover:underline">
          <Icon name="plus" />New chat
        </a>
        <label className="flex min-h-11 items-center gap-2.5 border-b-[3px] border-trim px-3.5 text-soft-on-wall focus-within:inset-ring-3 focus-within:inset-ring-lamp">
          <Icon name="search" />
          <input type="search" value={query} onChange={(event) => setQuery(event.target.value)} onKeyDown={(event) => { if (event.key === 'Escape') setQuery(''); }}
            placeholder="Search chats" aria-label="Search chats" className="min-h-10 w-full min-w-0 text-on-wall outline-none [&::-webkit-search-cancel-button]:[filter:brightness(0)_invert(1)]" />
        </label>
        <nav aria-label="Saved chats" className="min-h-0 flex-1 overflow-y-auto pt-3 pb-4 [scrollbar-color:var(--color-soft-on-wall)_transparent]">
          <p role="status" className={found ? 'px-3.5 pb-2 text-sm text-soft-on-wall' : 'sr-only'}>{found && `${found.size === 0 ? 'No chat has' : found.size === 1 ? '1 chat has' : `${found.size} chats have`} these words`}</p>
          {list?.length === 0 && <p className="px-3.5 text-sm text-soft-on-wall">Every chat gets a window here.</p>}
          {floorsOf(shown).map(({ name, chats }) => (
            <section key={name} className="px-3.5 not-first-of-type:mt-3.5 not-first-of-type:border-t-[3px] not-first-of-type:border-trim not-first-of-type:pt-3">
              <h2 className="mb-1 text-sm font-semibold text-soft-on-wall">{name}</h2>
              <ul>
                {chats.map((chat) => (
                  <Row key={chat.id} chat={chat} isOpen={chat.id === open} light={conversations[chat.id]?.writing ? 'flickering' : chat.id === open ? 'on' : 'off'}
                    excerpt={found?.get(chat.id) ?? null} onPick={onPick} onDelete={setDeleting} onProblem={onProblem} />
                ))}
              </ul>
            </section>
          ))}
          {unreadable > 0 && <p className="mt-4 px-3.5 text-sm text-soft-on-wall">{unreadable === 1 ? '1 more chat' : `${unreadable} more chats`} can't be read, because the file is damaged.</p>}
        </nav>
      </div>
      <p className="mx-2 rounded-t-[2px] bg-stone px-3 py-3 text-center text-sm font-semibold text-on-stone">Everything stays on this computer</p>
      {deleting && <DeleteDialog chat={deleting} onClose={() => setDeleting(null)} onDeleted={onNew} />}
    </aside>
  );
});
