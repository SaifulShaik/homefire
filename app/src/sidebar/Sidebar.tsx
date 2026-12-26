import { memo, type Ref, useEffect, useMemo, useState } from 'react';
import { addressOf, addressOfPage, type PageName } from '../address.ts';
import type { State } from '../chat/chats.ts';
import type { ChatSummary } from '../engine/api.ts';
import { chats } from '../store.ts';
import { ConfirmDialog } from '../parts/ConfirmDialog.tsx';
import { Mark } from '../parts/drawings.tsx';
import { Icon } from '../parts/icons.tsx';
import { groupsOf } from './days.ts';
import { Row } from './Row.tsx';
import { search } from './search.ts';

interface Props {
  ref: Ref<HTMLElement>;
  state: State;
  open: string | null;
  page: PageName | null;
  isShown: boolean;
  hasIdeas: boolean;  // whether the empty sky shows them
  onNew: () => void;
  onPick: () => void;
  onNear: (chat: string | null) => void;
  onProblem: (message: string) => void;
}

export const Sidebar = memo(function Sidebar({ ref, state: { list, unreadable, conversations, texts }, open, page, isShown, hasIdeas, onNew, onPick, onNear, onProblem }: Props) {
  const [query, setQuery] = useState('');
  const [deleting, setDeleting] = useState<ChatSummary | null>(null);
  const isSearching = query.trim() !== '';
  useEffect(() => { if (isSearching) void chats.loadTexts(); }, [isSearching, list]);
  const found = useMemo(() => (isSearching && list ? search(list, texts, query) : null), [isSearching, list, texts, query]);

  const shown = found ? list!.filter(({ id }) => found.has(id)) : list ?? [];
  const messagesOf = (id: string) => {
    const conversation = conversations[id];
    if (!conversation) return texts[id]?.lengths.length ?? 2;
    return conversation.messages.filter(({ role }) => role !== 'system').length + (conversation.writing ? 1 : 0);
  };
  return (
    // The list ends above the planet, because by day dark letters couldn't be read there.
    <aside ref={ref} id="chats" aria-label="Chats" hidden={!isShown}
      className="relative flex w-72 shrink-0 flex-col [--focus-offset:-3px] max-md:fixed max-md:inset-y-0 max-md:left-0 max-md:z-10 max-md:w-[min(320px,86vw)] max-md:bg-linear-to-b max-md:from-zenith max-md:to-sky">
      <p className="flex items-center gap-2.5 px-5 pt-4 pb-4 text-[21px]/[1.2] font-bold"><Mark />Homefire</p>
      <div className="flex flex-col gap-2 px-3.5 pb-3">
        <a href={addressOf(null)} onClick={onNew} className="flex min-h-11 items-center gap-2.5 rounded-xl bg-panel/70 px-3.5 font-semibold inset-ring-[1.5px] inset-ring-line/60 hover:inset-ring-ember">
          <Icon name="plus" />New chat
        </a>
        <label className="flex min-h-11 items-center gap-2.5 rounded-xl px-3.5 text-soft focus-within:bg-panel focus-within:inset-ring-3 focus-within:inset-ring-focus hover:bg-panel/50">
          <Icon name="search" />
          <input type="search" value={query} onChange={(event) => setQuery(event.target.value)} onKeyDown={(event) => { if (event.key === 'Escape') setQuery(''); }}
            placeholder="Search chats" aria-label="Search chats" className="min-h-10 w-full min-w-0 text-ink outline-none [&::-webkit-search-cancel-button]:[filter:grayscale(1)]" />
        </label>
      </div>
      <nav aria-label="Saved chats" className="min-h-0 flex-1 overflow-y-auto px-3.5 pt-1 pb-6 mask-b-from-[calc(100%-1.5rem)] [scrollbar-color:var(--color-line)_transparent]">
        <p role="status" className={found ? 'px-2 pb-2 text-sm text-soft' : 'sr-only'}>{found && `${found.size === 0 ? 'No chat has' : found.size === 1 ? '1 chat has' : `${found.size} chats have`} these words`}</p>
        {list?.length === 0 && <p className="px-2 text-sm text-soft">Your sky is still empty. Every chat becomes a constellation in it{hasIdeas && ', and the dotted ones are ideas to start with'}.</p>}
        {groupsOf(shown).map(({ name, chats }) => (
          <section key={name} className="not-first-of-type:mt-5">
            <h2 className="mb-1 px-2 text-sm font-semibold text-soft">{name}</h2>
            <ul>
              {chats.map((chat) => (
                <Row key={chat.id} chat={chat} messages={messagesOf(chat.id)} isOpen={chat.id === open} light={conversations[chat.id]?.writing ? 'working' : chat.id === open ? 'on' : 'off'}
                  excerpt={found?.get(chat.id) ?? null} onPick={onPick} onNear={onNear} onDelete={setDeleting} onProblem={onProblem} />
              ))}
            </ul>
          </section>
        ))}
        {unreadable > 0 && <p className="mt-4 px-2 text-sm text-soft">{unreadable === 1 ? '1 more chat' : `${unreadable} more chats`} can't be read, because the file is damaged.</p>}
      </nav>
      <nav aria-label="The app" className="flex gap-1.5 px-3.5 pt-1 pb-2 md:mb-23">
        {([['models', 'Models'], ['dashboard', 'Dashboard'], ['settings', 'Settings']] as const).map(([name, title]) => (
          <a key={name} href={addressOfPage(name)} aria-current={page === name ? 'page' : undefined} onClick={onPick}
            className={`flex min-h-11 flex-1 flex-col items-center justify-center rounded-xl py-1 text-sm font-semibold ${page === name ? 'bg-panel/70' : 'hover:bg-panel/45'}`}>
            <Icon name={name} />{title}
          </a>
        ))}
      </nav>
      {deleting && (
        <ConfirmDialog title="Delete this chat?" action="Delete chat" onClose={() => setDeleting(null)}
          text={`“${deleting.title}” will be gone from this computer for good, with all its questions and answers.`}
          onConfirm={() => chats.delete(deleting.id)} onDone={onNew} />
      )}
    </aside>
  );
});
