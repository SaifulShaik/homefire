// All chats and what happens in them. The pages only show what is in here, and several answers can be on their
// way at the same time, also in chats that nobody is looking at.
import { type Answer, type Api, type ChatSummary, EngineError, type Message } from '../engine/api.ts';
import { type Settings, usual } from '../settings/settings.ts';
import { titleFrom } from './title.ts';

export interface Conversation {
  messages: Message[];
  // The answer that is being written. It is empty as long as the model reads the question.
  writing: Answer | null;
  // Why the last question has no answer, or only a part of one.
  problem: string | null;
  // Why the latest messages aren't on the disk.
  unsaved: string | null;
}

export interface Text {
  updated: number;
  text: string;
  asked: string;
  said: string;  // by the model
  lengths: number[];  // of all messages
}

export interface State {
  list: ChatSummary[] | null;  // the latest one first. Null until it has arrived
  unreadable: number;  // chats whose files are damaged
  conversations: Record<string, Conversation>;  // the ones that have been opened
  texts: Record<string, Text>;  // everything that was said, to search in it and to draw the sky
}

const longestMessage = 100_000;  // bytes, the engine's limit

const messageOf = (error: unknown) => (error instanceof Error ? error.message : String(error));

export class Chats {
  private readonly api: Api;
  private readonly settings: () => Settings;
  private readonly listeners = new Set<() => void>();
  private readonly answers = new Map<string, AbortController>();
  private readonly saves = new Map<string, Promise<void>>();
  private state: State = { list: null, unreadable: 0, conversations: {}, texts: {} };
  private changes = 0;  // to the list of chats

  constructor(api: Api, settings = () => usual) {
    this.api = api;
    this.settings = settings;
  }

  read = () => this.state;
  subscribe = (listener: () => void) => {
    this.listeners.add(listener);
    return () => void this.listeners.delete(listener);
  };

  // Gets the list of chats again. Chats that were changed in another window are opened again too, because the
  // next question would otherwise overwrite those changes.
  async refresh(): Promise<void> {
    const { changes } = this;
    const { chats: list, unreadable } = await this.api.chats();
    // The list may be from before something that has happened here in the meantime.
    if (changes !== this.changes) return this.refresh();
    const before = new Map(this.state.list?.map((chat) => [chat.id, chat.updated]));
    this.set({ list, unreadable: unreadable.length });
    const changed = list.filter(({ id, updated }) => this.state.conversations[id] && !this.isBusy(id) && updated !== before.get(id));
    await Promise.all(changed.map(({ id }) => this.load(id)));
  }

  async open(id: string) {
    if (!this.state.conversations[id]) await this.load(id);
  }

  // Asks a question in a chat, or in a new one if `id` is null. Returns the chat's id as soon as the question is
  // saved. If that fails, nothing has changed.
  async ask(id: string | null, text: string): Promise<string> {
    if (new TextEncoder().encode(text).length > longestMessage) {
      throw new EngineError('too_large', 'This message is too long. It can have about 100,000 letters at most.');
    }
    const question: Message = { role: 'user', content: text };
    if (id === null) {
      const chat = await this.api.createChat(titleFrom(text), [question]);
      this.put(chat);
      this.change(chat.id, { messages: [question], writing: null, problem: null, unsaved: null });
      void this.answer(chat.id);
      return chat.id;
    }
    await this.askInstead(id, [...this.conversation(id).messages, question]);
    return id;
  }

  // Replaces a question and everything after it.
  async edit(id: string, index: number, text: string) {
    const { messages } = this.conversation(id);
    await this.askInstead(id, [...messages.slice(0, index), { role: 'user', content: text }]);
    // A title that came from the old question should match the new one. One that a person chose stays.
    const title = this.state.list?.find((chat) => chat.id === id)?.title;
    if (index === 0 && title === titleFrom(messages[0]!.content)) await this.rename(id, titleFrom(text));
  }

  // Answers the last question again. If nothing comes of that, the old answer is still there.
  tryAgain(id: string) {
    const { messages } = this.conversation(id);
    const last = messages.findLastIndex((message) => message.role === 'user');
    this.change(id, { messages: messages.slice(0, last + 1) });
    void this.answer(id, messages);
  }

  stop(id: string) {
    this.answers.get(id)?.abort();
  }

  async rename(id: string, title: string) {
    this.put(await this.api.changeChat(id, { title }));
  }

  async delete(id: string) {
    this.stop(id);
    await this.api.deleteChat(id);
    const { [id]: _, ...conversations } = this.state.conversations;
    ++this.changes;
    this.set({ conversations, list: this.state.list?.filter((chat) => chat.id !== id) ?? null });
  }

  // Reads what was said in every chat. The ones that haven't changed since the last time are left out.
  async loadTexts() {
    const changed = (this.state.list ?? []).filter(({ id, updated }) => this.state.texts[id]?.updated !== updated);
    const texts: State['texts'] = {};
    const readSome = async () => {
      for (let chat = changed.pop(); chat; chat = changed.pop()) {
        const saved = await this.api.openChat(chat.id).catch(() => null);  // for example, it was just deleted
        if (!saved) continue;
        const messages = saved.messages.filter(({ role }) => role !== 'system');
        const from = (role: string) => messages.filter((message) => message.role === role).map(({ content }) => content).join(' ');
        const text = messages.map(({ content }) => content).join(' ').replace(/\s+/g, ' ');
        texts[chat.id] = { updated: chat.updated, text, asked: from('user'), said: from('assistant'), lengths: messages.map(({ content }) => content.length) };
      }
    };
    // Browsers only open six connections to one address. A few have to stay free for the rest of the app.
    await Promise.all([readSome(), readSome(), readSome()]);
    if (Object.keys(texts).length > 0) this.set({ texts: { ...this.state.texts, ...texts } });
  }

  // Tries again to save what couldn't be saved, for example because the engine wasn't running.
  async saveAgain() {
    const unsaved = Object.keys(this.state.conversations).filter((id) => this.state.conversations[id]!.unsaved !== null);
    await Promise.all(unsaved.map((id) => this.save(id)));
  }

  // The page is being closed, so what has been written up to now would be lost.
  leave() {
    for (const [id, stopper] of this.answers) {
      const { messages, writing } = this.conversation(id);
      if (writing?.content) this.api.saveWhileLeaving(id, [...messages, { ...writing, finish_reason: 'cancelled' }]);
      // The browser is about to cut the connection anyway. That would look like a failure of the engine.
      stopper.abort();
    }
  }

  private set(change: Partial<State>) {
    this.state = { ...this.state, ...change };
    for (const listener of this.listeners) listener();
  }

  private change(id: string, change: Partial<Conversation>) {
    this.set({ conversations: { ...this.state.conversations, [id]: { ...this.state.conversations[id]!, ...change } } });
  }

  private conversation(id: string): Conversation {
    const conversation = this.state.conversations[id];
    if (!conversation) throw new EngineError('not_found', "This chat isn't open.");
    return conversation;
  }

  private isBusy(id: string) {
    return this.answers.has(id) || this.saves.has(id);
  }

  // Puts a new or changed chat into its place in the list.
  private put(chat: ChatSummary) {
    ++this.changes;
    const others = this.state.list?.filter(({ id }) => id !== chat.id) ?? [];
    this.set({ list: [...others, chat].sort((a, b) => b.updated - a.updated) });
  }

  private async load(id: string) {
    const { messages } = await this.api.openChat(id);
    if (!this.isBusy(id)) this.change(id, { messages, writing: null, problem: null, unsaved: null });
  }

  // The question is saved before it is shown, so that a refused one leaves everything as it was.
  private async askInstead(id: string, messages: Message[]) {
    if (this.answers.has(id)) throw new EngineError('busy', 'This chat is still being answered.');
    this.put(await this.api.changeChat(id, { messages }));
    this.change(id, { messages, unsaved: null });
    void this.answer(id);
  }

  // `before` is what the chat goes back to if there is no answer.
  private async answer(id: string, before = this.conversation(id).messages) {
    const stopper = new AbortController();
    this.answers.set(id, stopper);
    const { messages } = this.conversation(id);
    let answer: Answer = { role: 'assistant', content: '' };
    let problem: string | null = null;
    const show = (latest: Answer) => {
      answer = latest;
      if (this.answers.get(id) === stopper && this.state.conversations[id]) this.change(id, { writing: latest });
    };
    this.change(id, { writing: answer, problem: null });
    try {
      const { instructions, temperature, topP, topK, longest, seed } = this.settings();
      // They aren't saved with the chat, so that changing them later counts for old chats too. A chat that has its
      // own ones, because another program made it, keeps those.
      const asked: Message[] = instructions.trim() && messages[0]?.role !== 'system' ? [{ role: 'system', content: instructions.trim() }, ...messages] : messages;
      answer = await this.api.answer(asked, { temperature, top_p: topP, top_k: topK, max_tokens: longest, ...(seed !== null && { seed }) }, stopper.signal, show);
    } catch (error) {
      const stopped = stopper.signal.aborted;
      answer = { ...answer, finish_reason: stopped ? 'cancelled' : 'failed' };
      if (!stopped) problem = messageOf(error);
    }
    this.answers.delete(id);
    if (!this.state.conversations[id]) return;  // it was deleted in the meantime

    // An answer that ended before its first word is none, unless the model itself had nothing to say.
    const complete = answer.finish_reason === 'stop' || answer.finish_reason === 'length';
    if (!complete && !answer.content) return this.change(id, { messages: before, writing: null, problem });
    this.change(id, { messages: [...messages, answer], writing: null, problem });
    await this.save(id);
  }

  // One after the other for each chat, so that an older version can never overwrite a newer one.
  private save(id: string): Promise<void> {
    const saved = (this.saves.get(id) ?? Promise.resolve()).then(async () => {
      if (!this.state.conversations[id]) return;
      try {
        const chat = await this.api.changeChat(id, { messages: this.conversation(id).messages });
        if (!this.state.conversations[id]) return;  // it was deleted in the meantime
        this.put(chat);
        this.change(id, { unsaved: null });
      } catch (error) {
        if (this.state.conversations[id]) this.change(id, { unsaved: messageOf(error) });
      }
    });
    this.saves.set(id, saved);
    return saved.finally(() => {
      if (this.saves.get(id) === saved) this.saves.delete(id);
    });
  }
}
