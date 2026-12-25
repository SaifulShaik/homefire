import { useSyncExternalStore } from 'react';

// The page's address says which chat is open. So the browser's back button, reloading and bookmarks work.
export const addressOf = (chat: string | null) => (chat ? `#/chat/${chat}` : '#/');

const chatInAddress = () => location.hash.match(/^#\/chat\/([0-9a-f]{16})$/)?.[1] ?? null;
const onChange = (changed: () => void) => {
  addEventListener('hashchange', changed);
  return () => removeEventListener('hashchange', changed);
};
export const useChatInAddress = () => useSyncExternalStore(onChange, chatInAddress);
