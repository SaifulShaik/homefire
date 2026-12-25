import { useCallback, useEffect, useRef, useState } from 'react';
import type { Api, Model } from './api.ts';

export interface Models {
  list: Model[];
  memory: number;        // of this computer, in bytes
  speed: number | null;  // of the download, in bytes per second. Null until it is clear
}

const span = 5000;  // milliseconds. The speed is an average over this time, so that it doesn't jump around

// Asks which models there are, again and again while somebody wants to know or while one is being downloaded.
// Null means that the engine doesn't say.
export function useModels(api: Api, isNeeded: boolean): { models: Models | null; checkModels: () => void } {
  const [models, setModels] = useState<Models | null>(null);
  const check = useRef(() => {});

  useEffect(() => {
    let timer = 0, checking = false, again = false, over = false;
    let samples: { name: string; time: number; bytes: number }[] = [];
    check.current = async () => {
      // Something was changed while the last answer was on its way, so that one may be too old.
      if (checking) return void (again = true);
      checking = true;
      clearTimeout(timer);
      const now = await api.models().catch(() => null);
      checking = false;
      if (over) return;
      const time = performance.now(), running = now?.models.find(({ status }) => status === 'downloading');
      samples = running ? [...samples.filter((sample) => sample.name === running.name && time - sample.time < span), { name: running.name, time, bytes: running.downloaded_bytes }] : [];
      const passed = time - (samples[0]?.time ?? time), arrived = (samples.at(-1)?.bytes ?? 0) - (samples[0]?.bytes ?? 0);
      setModels(now && { list: now.models, memory: now.computer_memory_bytes, speed: passed >= 1000 && arrived > 0 ? (arrived / passed) * 1000 : null });
      if (again) {
        again = false;
        return check.current();
      }
      if (running || isNeeded) timer = window.setTimeout(check.current, running ? 400 : 2000);
    };
    check.current();
    return () => {
      over = true;
      clearTimeout(timer);
    };
  }, [api, isNeeded]);

  return { models, checkModels: useCallback(() => check.current(), []) };
}
