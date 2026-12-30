// Talks to the engine. docs/api.md describes every address and field.
import { noteAnswer, type Token } from '../dashboard/answers.ts';
import { readEvents } from './events.ts';

export interface Health {
  status: 'no_model' | 'loading' | 'ready' | 'failed';
  model: string | null;
  version: string;
  message?: string;
}

export interface Model {
  name: string;
  status: 'not_installed' | 'downloading' | 'installed';
  loaded: boolean;
  download_bytes: number;
  downloaded_bytes: number;
  memory_bytes: number;
  fits: boolean;
  message?: string;
}

// How an answer should be written. docs/api.md explains each of them.
export interface Options {
  temperature: number;
  top_p: number;
  top_k: number;
  max_tokens: number;
  seed?: number;
}

export interface Question {
  role: 'user' | 'system';
  content: string;
}

export interface Answer {
  role: 'assistant';
  content: string;
  model?: string;
  finish_reason?: 'stop' | 'length' | 'cancelled' | 'failed';
  completion_tokens?: number;
  first_token_seconds?: number;
  tokens_per_second?: number;
  dropped_messages?: number;
}

export type Message = Question | Answer;

interface Spread {
  median: number;
  p99: number;
}

export interface Metrics {
  gpu: string | null;  // null if the processor does the work
  running: number;
  waiting: number;
  cache_blocks: { used: number; kept: number; total: number };
  tokens_per_second: number | null;
  prompt_tokens_per_second: number | null;
  token_seconds: Spread | null;
  first_token_seconds: Spread | null;
}

export interface Step {
  index: number;
  seconds: number;
  read: number;
  written: number;
}

export interface CacheMap {
  total: number;
  block_tokens: number;
  blocks: [slot: number, owner: number, kept: boolean][];
}

export interface ChatSummary {
  id: string;
  title: string;
  created: number;
  updated: number;
}

export interface SavedChat extends ChatSummary {
  messages: Message[];
}

// `message` can be shown to a person. The code "unreachable" means that the engine doesn't respond at all.
export class EngineError extends Error {
  readonly code: string;
  constructor(code: string, message: string) {
    super(message);
    this.code = code;
  }
}

export class Api {
  private readonly base: string;

  // The app comes from the engine's own address, so it needs no other one. The tests do.
  constructor(base = '') {
    this.base = base;
  }

  health = () => this.read<Health>('GET', '/health');
  models = () => this.read<{ models: Model[]; computer_memory_bytes: number }>('GET', '/api/models');
  downloadModel = (model: string) => this.read<Model>('POST', '/api/models/download', { model });
  pauseDownload = async () => void (await this.send('DELETE', '/api/models/download'));
  deleteModel = async (model: string) => void (await this.send('DELETE', `/api/models/${encodeURIComponent(model)}`));
  loadModel = (model: string) => this.read<Health>('POST', '/api/models/load', { model });

  metrics = async (signal: AbortSignal): Promise<Metrics> => (await this.send('GET', '/metrics', undefined, { signal })).json();
  cache = async (signal: AbortSignal): Promise<CacheMap> => (await this.send('GET', '/api/cache', undefined, { signal })).json();
  async *steps(signal: AbortSignal): AsyncGenerator<Step> {
    const response = await this.send('GET', '/api/steps', undefined, { signal });
    for await (const data of readEvents(response.body!)) yield JSON.parse(data);
  }

  chats = () => this.read<{ chats: ChatSummary[]; unreadable: string[] }>('GET', '/api/chats');
  openChat = (id: string) => this.read<SavedChat>('GET', `/api/chats/${id}`);
  createChat = (title: string, messages: Message[]) => this.read<ChatSummary>('POST', '/api/chats', { title, messages });
  changeChat = (id: string, changes: { title?: string; messages?: Message[] }) =>
    this.read<ChatSummary>('PATCH', `/api/chats/${id}`, changes);
  deleteChat = async (id: string) => void (await this.send('DELETE', `/api/chats/${id}`));

  // Saves messages while the page is being closed. The browser finishes this even after the page is gone, but
  // only up to 64 kB, and nobody hears about the result.
  saveWhileLeaving(id: string, messages: Message[]) {
    void this.send('PATCH', `/api/chats/${id}`, { messages }, { keepalive: true }).catch(() => {});
  }

  // Asks the model for the next answer in a conversation. `onProgress` gets the answer so far, again and again.
  // The oldest messages are left out if everything together is too long for the model.
  async answer(messages: Message[], options: Options, signal: AbortSignal, onProgress: (answer: Answer) => void): Promise<Answer> {
    const request = {
      messages: messages.map(({ role, content }) => ({ role, content })),
      stream: true,
      stream_options: { include_usage: true },
      truncation: 'auto',
      logprobs: true,
      ...options,
    };
    const response = await this.send('POST', '/v1/chat/completions', request, { signal });
    let answer: Answer = { role: 'assistant', content: '' };
    const tokens: Token[] = [];
    try {
      for await (const data of readEvents(response.body!)) {
        if (data === '[DONE]') return answer;
        const event = JSON.parse(data);
        if (event.error) throw new EngineError(event.error.code, event.error.message);
        const choice = event.choices[0];
        answer = { ...answer, model: event.model };
        if (event.dropped_messages) answer.dropped_messages = event.dropped_messages;
        if (choice?.delta.content) answer.content += choice.delta.content;
        if (choice?.logprobs) tokens.push(...choice.logprobs.content);
        if (choice?.finish_reason) answer.finish_reason = choice.finish_reason;
        if (event.usage) answer.completion_tokens = event.usage.completion_tokens;
        if (event.timings) answer = { ...answer, ...event.timings };
        onProgress(answer);
      }
    } catch (error) {
      // Every browser has its own words for a connection that breaks off, and none of them would help.
      if (signal.aborted || error instanceof EngineError) throw error;
    } finally {
      noteAnswer(messages.at(-1)!.content, tokens);
    }
    throw new EngineError('unreachable', 'The engine stopped in the middle of the answer.');
  }

  private async read<Result>(method: string, path: string, body?: object): Promise<Result> {
    return (await this.send(method, path, body)).json();
  }

  private async send(method: string, path: string, body?: object, options: RequestInit = {}): Promise<Response> {
    let response: Response;
    try {
      response = await fetch(this.base + path, {
        method,
        ...(body && { headers: { 'Content-Type': 'application/json' }, body: JSON.stringify(body) }),
        ...options,
      });
    } catch (error) {
      if (options.signal?.aborted) throw error;
      throw new EngineError('unreachable', "The engine isn't running.");
    }
    if (response.ok) return response;
    const problem = await response.json().catch(() => null);
    throw new EngineError(problem?.error?.code ?? 'failed', problem?.error?.message ?? `Something went wrong (${response.status}).`);
  }
}
