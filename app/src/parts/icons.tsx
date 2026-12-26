import type { ReactNode } from 'react';

const shapes = {
  chats: <><rect x="2.5" y="3.5" width="15" height="13" rx="1.5" /><path d="M7.5 3.5v13" /></>,
  plus: <path d="M10 4v12M4 10h12" />,
  search: <><circle cx="8.8" cy="8.8" r="5.3" /><path d="m13 13 4 4" /></>,
  send: <><path d="M16 4.5v5a2 2 0 0 1-2 2H4.5" /><path d="M8 8l-3.7 3.5L8 15" /></>,
  stop: <rect x="5" y="5" width="10" height="10" rx="1" fill="currentColor" />,
  copy: <><rect x="7" y="7" width="9.5" height="9.5" rx="1.5" /><path d="M13 4.3A1.3 1.3 0 0 0 11.7 3H4.5A1.5 1.5 0 0 0 3 4.5v7.2A1.3 1.3 0 0 0 4.3 13" /></>,
  done: <path d="m4 10.5 4 4 8-9" />,
  again: <><path d="M16 10a6 6 0 1 1-1.9-4.4" /><path d="M16.3 2.8v3.5h-3.5" /></>,
  edit: <path d="m4 16 .8-3.4L13.4 4a1.4 1.4 0 0 1 2 0l.6.6a1.4 1.4 0 0 1 0 2L7.4 15.2 4 16Z" />,
  delete: <path d="M3.5 5.5h13M8 5.5V3.5h4v2M5.5 5.5l.7 11h7.6l.7-11M8.5 8.5v5M11.5 8.5v5" />,
  sun: <><circle cx="10" cy="10" r="3.4" /><path d="M10 2.5v1.6M10 15.9v1.6M2.5 10h1.6M15.9 10h1.6M4.7 4.7l1.1 1.1M14.2 14.2l1.1 1.1M15.3 4.7l-1.1 1.1M5.8 14.2l-1.1 1.1" /></>,
  moon: <path d="M16.2 11.7A6.7 6.7 0 0 1 8.3 3.8a6.7 6.7 0 1 0 7.9 7.9Z" />,
  back: <path d="M16 10H4M9 5l-5 5 5 5" />,
  models: <><circle cx="10" cy="10" r="4" /><path d="M13.6 8.2c2.5-.5 4.2-.4 4.4.3.3 1.1-3 3-7.4 4.2S2.3 13.9 2 12.8c-.2-.7 1.2-1.8 3.7-2.9" /></>,
  settings: <><path d="M3 6h7.5M15 6h2M3 14h2M9.5 14H17" /><circle cx="12.7" cy="6" r="2.2" /><circle cx="7.2" cy="14" r="2.2" /></>,
  dashboard: <path d="M3 16.5h14M5 13.5v-4M8.5 13.5v-9M12 13.5v-6M15.5 13.5V7" />,
  download: <path d="M10 3v9M6 8.5l4 4 4-4M4 16.5h12" />,
  pause: <path d="M7 5v10M13 5v10" strokeWidth="2.4" />,
  system: <><rect x="2.5" y="4" width="15" height="10" rx="1.5" /><path d="M7 17h6" /></>,
  down: <path d="M10 4v12M5 11l5 5 5-5" />,
} satisfies Record<string, ReactNode>;

// Every icon stands next to its name or in a button that has one, so screen readers skip it.
export function Icon({ name }: { name: keyof typeof shapes }) {
  return (
    <svg className="size-5 shrink-0" viewBox="0 0 20 20" fill="none" stroke="currentColor" strokeWidth="1.6" strokeLinecap="round" strokeLinejoin="round" aria-hidden="true">
      {shapes[name]}
    </svg>
  );
}
