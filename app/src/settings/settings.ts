// How the model should answer. This browser remembers it, and it counts for every chat, from the next answer on.
import { recall, remember } from '../parts/memory.ts';

export interface Settings {
  instructions: string;  // the system prompt. Empty means the model's own one
  temperature: number;
  topP: number;
  topK: number;          // 0 means no limit
  longest: number;       // in tokens
  seed: number | null;   // null means a new one for every answer
}

// The same as the engine uses if a request leaves them out. docs/api.md has them too.
export const usual: Settings = { instructions: '', temperature: 0.2, topP: 0.9, topK: 0, longest: 512, seed: null };

export const limits = {
  instructions: 4000,  // letters
  temperature: [0, 2],
  topP: [0.05, 1],
  topK: [0, 1000],
  longest: [1, 8192],
  seed: [0, 999_999_999],
} as const;

const isWithin = (value: unknown, [least, most]: readonly [number, number]): value is number => typeof value === 'number' && value >= least && value <= most;
export const isWhole = (value: unknown, range: readonly [number, number]): value is number => Number.isInteger(value) && isWithin(value, range);

// What a browser remembers can be from an older version of the app, or changed by hand.
export function settingsFrom(remembered: string | null): Settings {
  let found: Partial<Record<keyof Settings, unknown>> = {};
  try {
    found = JSON.parse(remembered ?? '{}') ?? {};
  } catch {}
  const { instructions, temperature, topP, topK, longest, seed } = found;
  return {
    instructions: typeof instructions === 'string' ? instructions.slice(0, limits.instructions) : usual.instructions,
    temperature: isWithin(temperature, limits.temperature) ? temperature : usual.temperature,
    topP: isWithin(topP, limits.topP) ? topP : usual.topP,
    topK: isWhole(topK, limits.topK) ? topK : usual.topK,
    longest: isWhole(longest, limits.longest) ? longest : usual.longest,
    seed: isWhole(seed, limits.seed) ? seed : usual.seed,
  };
}

export class SettingsStore {
  private readonly listeners = new Set<() => void>();
  private state = settingsFrom(recall('settings'));

  constructor() {
    // Homefire can be open in two windows, and they should agree.
    globalThis.addEventListener?.('storage', ({ key }) => { if (key === 'settings') this.set(settingsFrom(recall('settings'))); });
  }

  read = () => this.state;
  subscribe = (listener: () => void) => {
    this.listeners.add(listener);
    return () => void this.listeners.delete(listener);
  };

  change(changes: Partial<Settings>) {
    this.set({ ...this.state, ...changes });
    remember('settings', JSON.stringify(this.state));
  }

  private set(state: Settings) {
    this.state = state;
    for (const listener of this.listeners) listener();
  }
}
