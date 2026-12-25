import { useSyncExternalStore } from 'react';

// Whether something about the window or the computer is true, and keeps up when that changes.
function mediaHook(query: string): () => boolean {
  const media = matchMedia(query);
  const subscribe = (changed: () => void) => {
    media.addEventListener('change', changed);
    return () => media.removeEventListener('change', changed);
  };
  return () => useSyncExternalStore(subscribe, () => media.matches);
}

export const useIsCalm = mediaHook('(prefers-reduced-motion: reduce)');
export const useIsWide = mediaHook('(min-width: 48rem)');  // the same limit as `md:` in the styles
export const useSystemIsLight = mediaHook('(prefers-color-scheme: light)');
