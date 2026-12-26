import { type ReactNode, useCallback, useEffect, useRef, useState, useSyncExternalStore } from 'react';
import { addressOf, addressOfPage, usePlace } from './address.ts';
import { Conversation } from './chat/Conversation.tsx';
import { MessageBox } from './chat/MessageBox.tsx';
import { Welcome } from './chat/Welcome.tsx';
import { DashboardPage } from './dashboard/DashboardPage.tsx';
import { type Engine, shortName, useEngine } from './engine/useEngine.ts';
import { useModels } from './engine/useModels.ts';
import { type Activity, Header } from './Header.tsx';
import { FirstModel, ModelsPage } from './models/ModelsPage.tsx';
import { Horizon } from './sky/Horizon.tsx';
import { Sky, type SkyHandle } from './sky/Sky.tsx';
import { PlainLink } from './parts/buttons.tsx';
import { useIsWide } from './parts/media.ts';
import { recall, remember } from './parts/memory.ts';
import { Notice } from './parts/Notice.tsx';
import { useTheme } from './parts/theme.ts';
import { SettingsPage } from './settings/SettingsPage.tsx';
import { Sidebar } from './sidebar/Sidebar.tsx';
import { api, chats } from './store.ts';

const Command = ({ children }: { children: string }) => <code className="font-mono text-[0.9em] font-semibold wrap-anywhere">{children}</code>;

// What is wrong with the engine, and what to do about it.
function engineProblem(engine: Engine, hasUnsaved: boolean): ReactNode {
  switch (engine.status) {
    case 'gone': return <>The engine isn't running. Start it again with <Command>./build/homefire serve</Command>, and this page goes on by itself.{hasUnsaved && ' Keep it open until then, because the latest messages are only saved once the engine is back.'}</>;
    case 'no_model': return 'There is no model on this computer yet, so nothing can be answered.';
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
  const { theme, choice, choose } = useTheme();
  const [listIsClosed, setListIsClosed] = useState(() => recall('chats') === 'closed');  // in a wide window
  const [drawerIsOpen, setDrawerIsOpen] = useState(false);  // in a narrow one, where the list covers the chat
  const [near, setNear] = useState<string | null>(null);  // the chat under the mouse, in the list or in the sky
  const [drafts, setDrafts] = useState<Record<string, string>>({});
  const [problem, setProblem] = useState<string | null>(null);
  const field = useRef<HTMLTextAreaElement>(null);
  const sky = useRef<SkyHandle>(null);
  const [room, aside, reading] = [useRef<HTMLDivElement>(null), useRef<HTMLElement>(null), useRef<HTMLDivElement>(null)];

  // A chat that isn't there, for example because it was deleted, leads to a new one.
  const { chat: inAddress, page } = usePlace();
  const chat = inAddress && (!list || list.some(({ id }) => id === inAddress)) ? inAddress : null;
  const conversation = chat ? conversations[chat] : undefined;
  const title = list?.find(({ id }) => id === chat)?.title;
  useEffect(() => {
    if (inAddress && !chat) location.replace(addressOf(null));
  }, [inAddress, chat]);
  useEffect(() => {
    const name = title ?? (page && { models: 'Models', dashboard: 'Dashboard', settings: 'Settings' }[page]);
    document.title = name ? `${name} · Homefire` : 'Homefire';
  }, [title, page]);

  // Where the pages about models and settings lead back to.
  const [cameFrom, setCameFrom] = useState<string | null>(null);
  useEffect(() => { if (!page) setCameFrom(chat); }, [page, chat]);
  const { models, checkModels } = useModels(api, page === 'models' || engine.status === 'no_model');
  const onModels = useCallback(() => {
    checkModels();
    checkEngine();
  }, [checkModels, checkEngine]);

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
    const button = field.current!.form!.querySelector('[type=submit]')!.getBoundingClientRect();
    const id = await chats.ask(chat, text);
    sky.current!.launch(button, id);
    setDraft('');
    setProblem(null);
    if (id !== chat) location.hash = addressOf(id);
  };

  // On a phone, this would open its keyboard.
  useEffect(() => {
    setProblem(null);
    if (isWide) field.current?.focus();
  }, [chat, page, isWide]);

  // Stop and Try again are gone after a click, and would take the focus with them.
  const isWriting = !!conversation?.writing;
  useEffect(() => {
    if (isWide && document.activeElement === document.body) field.current?.focus();
  }, [isWriting, isWide]);

  const showsList = isWide ? !listIsClosed : drawerIsOpen;
  const covered = !isWide && drawerIsOpen;
  const toggleList = () => {
    if (!isWide) return setDrawerIsOpen(!drawerIsOpen);
    setListIsClosed(!listIsClosed);
    remember('chats', listIsClosed ? null : 'closed');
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
      document.getElementById('chats-button')?.focus();
    };
  }, [covered, closeDrawer]);

  const writing = conversation?.writing;
  const activity: Activity = !writing ? null : writing.content ? 'writing' : 'reading';
  const hasUnsaved = Object.values(conversations).some(({ unsaved }) => unsaved !== null);
  const isFirst = !chat && !page && engine.status === 'no_model';
  const text = isFirst ? problem : engineProblem(engine, hasUnsaved) ?? problem;
  const notice = text && <Notice action={(engine.status === 'no_model' || engine.status === 'failed') && !page && !isFirst && <PlainLink to={addressOfPage('models')}>Choose a model</PlainLink>}>{text}</Notice>;
  const hint = isFirst ? 'You can write your question already. It waits here until the model is ready.' : engine.status === 'loading' ? `${shortName(engine.model!)} is loading. You can write your question already.` : null;
  const back = addressOf(cameFrom);
  const warmth = Object.values(conversations).some(({ writing }) => writing) ? 'working' : draft.trim() ? 'typing' : 'calm';
  const pickIdea = (text: string) => {
    setDraft(text);
    if (page) location.hash = addressOf(null);
    field.current?.focus();
  };
  // Next to something to read, the sky moves to the side, or behind it if the window isn't wide enough.
  const isReading = chat !== null || page !== null;
  return (
    // `clip`, because the browser itself can still scroll what is only `hidden`.
    <div className="relative isolate flex h-dvh overflow-clip">
      <Sky ref={sky} state={state} open={chat} near={near} onNear={setNear} onIdea={pickIdea} theme={theme} room={room} quiet={[aside, reading]} />
      <Horizon warmth={warmth} />
      <Sidebar ref={aside} state={state} open={chat} page={page} isShown={showsList} hasIdeas={!isFirst} onNew={startNew} onPick={closeDrawer} onNear={setNear} onProblem={setProblem} />
      {covered && <div onClick={closeDrawer} className="fixed inset-0 z-5 bg-shade" />}
      {/* The sky lies behind all of this. Clicks have to get through to it wherever there is nothing else. */}
      <div inert={covered} className="@container pointer-events-none relative flex min-w-0 flex-1 flex-col *:pointer-events-auto">
        <div ref={room} className={`pointer-events-none! absolute top-16 bottom-52 ${isReading ? 'right-0 bottom-28 left-0 @min-[60rem]:left-auto @min-[60rem]:w-[clamp(18rem,33cqw,34rem)]' : 'inset-x-3'}`} />
        <Header engine={engine} activity={activity} isDownloading={models?.list.some(({ status }) => status === 'downloading') ?? false} showsList={showsList} onToggleList={toggleList} theme={theme} onSwitchTheme={() => choose(theme === 'dark' ? 'light' : 'dark')} />
        <div className="pointer-events-none! relative flex min-h-0 flex-1">
          <div className="relative flex min-w-0 flex-1 flex-col *:pointer-events-auto">
            <div ref={reading} hidden={!isReading && !isFirst} className="pointer-events-none! absolute inset-y-0 left-1/2 w-full max-w-180 -translate-x-1/2" />
            {page === 'models' ? <ModelsPage models={models} engine={engine} onChange={onModels} back={back} notice={notice} />
              : page === 'dashboard' ? <DashboardPage api={api} isReady={engine.status === 'ready'} back={back} notice={notice} />
              : page === 'settings' ? <SettingsPage choice={choice} onChoose={choose} back={back} notice={notice} />
              : isFirst ? <FirstModel models={models} engine={engine} onChange={onModels} />
              : chat ? conversation && title !== undefined
              ? <Conversation key={chat} chat={chat} title={title} content={conversation} isReady={engine.status === 'ready'} isRunning={isRunning} />
              : <main className="flex-1" />
              : <Welcome />}
            {!page && <MessageBox field={field} text={draft} onText={setDraft} onSend={send} onStop={() => chat && chats.stop(chat)} isReady={engine.status === 'ready'} isWriting={isWriting}
              notice={notice} hint={hint} />}
          </div>
          {/* Open sky next to an open chat, if the window is wide enough. */}
          <div className={`shrink-0 transition-[width] duration-500 ease-[cubic-bezier(0.16,1,0.3,1)] ${isReading ? 'w-0 @min-[60rem]:w-[clamp(18rem,33cqw,34rem)]' : 'w-0'}`} />
        </div>
      </div>
    </div>
  );
}
