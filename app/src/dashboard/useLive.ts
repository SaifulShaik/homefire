import { useEffect, useState } from 'react';
import type { Api, CacheMap, Metrics, Step } from '../engine/api.ts';

export interface Live {
  metrics: Metrics;
  cache: CacheMap;
  steps: Step[];  // the latest ones, oldest first
}

export const mostSteps = 120;
const pause = (milliseconds: number) => new Promise((done) => setTimeout(done, milliseconds));

// What the engine is doing right now, or null while it can't be reached. Old numbers are never kept: as soon as the
// connection breaks, they are gone, and it is tried again every second.
export function useLive(api: Api): Live | null {
  const [live, setLive] = useState<Live | null>(null);
  useEffect(() => {
    const over = new AbortController();
    const run = async () => {
      while (!over.signal.aborted) {
        const connection = new AbortController();
        const end = () => connection.abort();
        over.signal.addEventListener('abort', end);
        let steps: Step[] = [];
        const watch = async () => {
          for await (const step of api.steps(connection.signal)) steps = [...steps, step].slice(-mostSteps);
          throw new Error('The stream ended.');
        };
        const ask = async () => {
          // Twice a second is enough for the eye, and costs the engine nothing that can be noticed.
          for (; !connection.signal.aborted; await pause(500)) {
            if (document.hidden) continue;
            const [metrics, cache] = await Promise.all([api.metrics(connection.signal), api.cache(connection.signal)]);
            if (!connection.signal.aborted) setLive({ metrics, cache, steps });
          }
        };
        await Promise.race([watch(), ask()]).catch(() => {});
        end();
        over.signal.removeEventListener('abort', end);
        if (over.signal.aborted) return;
        setLive(null);
        await pause(1000);
      }
    };
    void run();
    return () => over.abort();
  }, [api]);
  return live;
}
