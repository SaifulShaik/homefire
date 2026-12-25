// What to tell a person about a model.
import type { Model } from '../engine/api.ts';
import type { Engine } from '../engine/useEngine.ts';

const uses: Record<string, string> = {
  'SmolLM2-135M-Instruct': 'Quick, but often wrong. Good for trying things out.',
  'SmolLM2-360M-Instruct': 'A little better, and still fine for computers with little memory.',
  'SmolLM2-1.7B-Instruct': 'The best of the three, for real chatting.',
};
export const useOf = (model: Model) => uses[model.name] ?? '';

// Files are counted in thousands, as in the Finder, and memory in steps of 1024, as on the label of a computer.
export const fileSize = (bytes: number) => (bytes < 1e9 ? `${Math.round(bytes / 1e6)} MB` : `${(bytes / 1e9).toFixed(2)} GB`);
export const memorySize = (bytes: number) => `${Number((bytes / 2 ** 30).toFixed(1))} GB`;

export function timeLeft(bytes: number, speed: number): string {
  const seconds = bytes / speed;
  if (seconds < 90) return `about ${Math.max(1, Math.round(seconds))} s left`;
  return seconds < 5400 ? `about ${Math.round(seconds / 60)} min left` : `about ${Math.round(seconds / 3600)} hours left`;
}

export type State = 'missing' | 'started' | 'downloading' | 'installed' | 'loading' | 'in use';
export function stateOf(model: Model, engine: Engine): State {
  if (model.status === 'downloading') return 'downloading';
  if (model.status === 'not_installed') return model.downloaded_bytes > 0 ? 'started' : 'missing';
  if (engine.model === model.name && engine.status === 'loading') return 'loading';
  return engine.model === model.name && engine.status === 'ready' ? 'in use' : 'installed';
}
