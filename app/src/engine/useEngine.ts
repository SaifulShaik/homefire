import { useCallback, useEffect, useRef, useState } from 'react';
import { recall, remember } from '../parts/memory.ts';
import type { Api, Health } from './api.ts';

export type Engine = Health | { status: 'connecting' | 'gone'; model: null };

// "SmolLM2-135M-Instruct" is what the file is called. People say "SmolLM2 135M".
export const shortName = (model: string) => model.replace(/-Instruct$/, '').replaceAll('-', ' ');

// The model that was used last, or else the largest one that this computer can run.
async function modelToLoad(api: Api): Promise<string | undefined> {
  const usable = (await api.models()).models.filter((model) => model.status === 'installed' && model.fits).map((model) => model.name);
  const last = recall('model');
  return last && usable.includes(last) ? last : usable.at(-1);
}

// An engine that has just started has no model yet, so the app picks one.
async function askEngine(api: Api): Promise<Engine> {
  try {
    const health = await api.health();
    const model = health.status === 'no_model' ? await modelToLoad(api) : undefined;
    return model ? await api.loadModel(model) : health;
  } catch {
    return { status: 'gone', model: null };
  }
}

// Keeps asking the engine how it is, so that the page notices when it stops and when it is back.
export function useEngine(api: Api): { engine: Engine; checkEngine: () => void } {
  const [engine, setEngine] = useState<Engine>({ status: 'connecting', model: null });
  const check = useRef(() => {});

  useEffect(() => {
    let timer = 0, checking = false, over = false;
    check.current = async () => {
      if (checking) return;
      checking = true;
      clearTimeout(timer);
      const now = await askEngine(api);
      checking = false;
      if (over) return;
      if (now.status === 'ready') remember('model', now.model);
      setEngine((before) => (JSON.stringify(before) === JSON.stringify(now) ? before : now));
      timer = window.setTimeout(check.current, now.status === 'ready' ? 3000 : now.status === 'loading' ? 200 : 1000);
    };
    check.current();
    return () => {
      over = true;
      clearTimeout(timer);
    };
  }, [api]);

  return { engine, checkEngine: useCallback(() => check.current(), []) };
}
