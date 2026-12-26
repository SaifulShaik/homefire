import { useSyncExternalStore } from 'react';

// The page's address says what is open. So the browser's back button, reloading and bookmarks work.
export const addressOf = (chat: string | null) => (chat ? `#/chat/${chat}` : '#/');
export const addressOfPage = (page: PageName) => `#/${page}`;

export type PageName = 'models' | 'dashboard' | 'settings';
export interface Place {
  chat: string | null;
  page: PageName | null;
}

export function placeIn(address: string): Place {
  return {
    chat: address.match(/^#\/chat\/([0-9a-f]{16})$/)?.[1] ?? null,
    page: (address.match(/^#\/(models|dashboard|settings)$/)?.[1] as PageName | undefined) ?? null,
  };
}

const onChange = (changed: () => void) => {
  addEventListener('hashchange', changed);
  return () => removeEventListener('hashchange', changed);
};
export const usePlace = () => placeIn(useSyncExternalStore(onChange, () => location.hash));
