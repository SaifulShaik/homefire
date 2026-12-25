import { type ReactNode, useCallback, useEffect, useRef, useState, useSyncExternalStore } from 'react';
import { addressOf, useChatInAddress } from './address.ts';
import { Conversation } from './chat/Conversation.tsx';
import { MessageBox } from './chat/MessageBox.tsx';
import { Welcome } from './chat/Welcome.tsx';
import { type Engine, useEngine } from './engine/useEngine.ts';
import { type Activity, Header } from './Header.tsx';
import { useIsWide } from './parts/media.ts';
import { recall, remember } from './parts/memory.ts';
import { Notice } from './parts/Notice.tsx';
import { Sidebar } from './sidebar/Sidebar.tsx';
import { api, chats } from './store.ts';

const Command = ({ children }: { children: string }) => <code className="font-mono text-[0.9em] font-semibold wrap-anywhere">{children}</code>;

// What is wrong with the engine, and what to do about it.
function engineProblem(engine: Engine, hasUnsaved: boolean): ReactNode {
  switch (engine.status) {
    case 'gone': return <>The engine isn't running. Start it again with <Command>./build/homefire serve</Command>, and this page goes on by itself.{hasUnsaved && ' Keep it open until then, because the latest messages are only saved once the engine is back.'}</>;
    case 'no_model': return <>There is no model on this computer yet. Download one in another terminal window: <Command>./build/homefire download SmolLM2-135M-Instruct</Command>. It is loaded as soon as it is there.</>;
    case 'failed': return engine.message;
    default: return null;
  }
}

export function App() {
  const state = useSyncExternalStore(chats.subscribe, chats.read);
  const { list, conversations } = state;
  const { engine, checkEngine } = useEngine(api);
  const isRunning = engine.status !== 'connecting' && engine.status !== 'gone';
  const isWide = useIsWide();
  const [houseIsClosed, setHouseIsClosed] = useState(() => recall('house') === 'closed');  // in a wide window
  const [drawerIsOpen, setDrawerIsOpen] = useState(false);  // in a narrow one, where the house covers the chat
  const [drafts, setDrafts] = useState<Record<string, string>>({});
  const [problem, setProblem] = useState<string | null>(null);
  const field = useRef<HTMLTextAreaElement>(null);

  // A chat that isn't there, for example because it was deleted, leads to a new one.
  const inAddress = useChatInAddress();
  const chat = inAddress && (!list || list.some(({ id }) => id === inAddress)) ? inAddress : null;
  const conversation = chat ? conversations[chat] : undefined;
  const title = list?.find(({ id }) => id === chat)?.title;
  useEffect(() => {
    if (inAddress && !chat) location.replace(addressOf(null));
  }, [inAddress, chat]);
  useEffect(() => {
    document.title = title ? `${title} · Homefire` : 'Homefire';
  }, [title]);

  // Whenever the engine is there again: get the chats, and save what couldn't be saved without it.
  useEffect(() => {
    if (!isRunning) return;
    void chats.saveAgain();
    chats.refresh().catch(() => checkEngine());
  }, [isRunning, checkEngine]);
  useEffect(() => {
    if (chat && list && isRunning && !conversation) chats.open(chat).catch((error: Error) => setProblem(`This chat couldn't be opened. ${error.message}`));
  }, [chat, list, isRunning, conversation]);
  useEffect(() => {
    const onReturn = () => {
      checkEngine();
      chats.refresh().catch(() => {});
    };
    const onLeave = () => chats.leave();
    addEventListener('focus', onReturn);
    addEventListener('pagehide', onLeave);
    return () => {
      removeEventListener('focus', onReturn);
      removeEventListener('pagehide', onLeave);
    };
  }, [checkEngine]);

  const draft = drafts[chat ?? ''] ?? '';
  const setDraft = (text: string) => setDrafts((all) => ({ ...all, [chat ?? '']: text }));
  const send = async (text: string) => {
    const id = await chats.ask(chat, text);
    setDraft('');
    setProblem(null);
    if (id !== chat) location.hash = addressOf(id);
  };

  // On a phone, this would open its keyboard.
  useEffect(() => {
    setProblem(null);
    if (isWide) field.current?.focus();
  }, [chat, isWide]);

  // Stop and Try again are gone after a click, and would take the focus with them.
  const isWriting = !!conversation?.writing;
  useEffect(() => {
    if (isWide && document.activeElement === document.body) field.current?.focus();
  }, [isWriting, isWide]);

  const showsHouse = isWide ? !houseIsClosed : drawerIsOpen;
  const covered = !isWide && drawerIsOpen;
  const toggleHouse = () => {
    if (!isWide) return setDrawerIsOpen(!drawerIsOpen);
    setHouseIsClosed(!houseIsClosed);
    remember('house', houseIsClosed ? null : 'closed');
  };
  const closeDrawer = useCallback(() => setDrawerIsOpen(false), []);
  const startNew = useCallback(() => {
    setDrawerIsOpen(false);
    field.current?.focus();  // also if this is a new chat already, and nothing else happens
  }, []);
  useEffect(() => {
    if (!covered) return;
    const onKey = (event: KeyboardEvent) => { if (event.key === 'Escape' && !event.defaultPrevented) closeDrawer(); };
    addEventListener('keydown', onKey);
    return () => {
      removeEventListener('keydown', onKey);
      document.getElementById('house-button')?.focus();
    };
  }, [covered, closeDrawer]);

  const writing = conversation?.writing;
  const othersWrite = Object.entries(conversations).some(([id, other]) => id !== chat && other.writing?.content);
  const activity: Activity = !writing ? null : writing.content ? 'writing' : othersWrite ? 'waiting' : 'reading';
  const hasUnsaved = Object.values(conversations).some(({ unsaved }) => unsaved !== null);
  const notice = engineProblem(engine, hasUnsaved) ?? problem;
  return (
    <div className="flex h-dvh overflow-hidden">
      <Sidebar state={state} open={chat} isShown={showsHouse} onNew={startNew} onPick={closeDrawer} onProblem={setProblem} />
      {covered && <div onClick={closeDrawer} className="fixed inset-0 z-5 bg-shade" />}
      <div inert={covered} className="flex min-w-0 flex-1 flex-col">
        <Header engine={engine} activity={activity} showsHouse={showsHouse} onToggleHouse={toggleHouse} />
        {chat ? conversation && title !== undefined
          ? <Conversation key={chat} chat={chat} title={title} content={conversation} isReady={engine.status === 'ready'} isRunning={isRunning} />
          : <main className="flex-1" />
          : <Welcome hasText={draft.trim() !== ''} />}
        <MessageBox field={field} text={draft} onText={setDraft} onSend={send} onStop={() => chat && chats.stop(chat)} isReady={engine.status === 'ready'} isWriting={isWriting}
          notice={notice && <Notice>{notice}</Notice>} />
      </div>
    </div>
  );
}
