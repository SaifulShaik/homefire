import { type ReactNode, useEffect, useRef } from 'react';
import { Icon } from './icons.tsx';

// A page that isn't a chat. It ends above the planet, like the list of chats does.
export function Page({ title, back, notice, children }: { title: string; back: string; notice: ReactNode; children: ReactNode }) {
  const main = useRef<HTMLElement>(null);
  // The link that led here is somewhere else on the screen. From here on, the keyboard should be in the page.
  useEffect(() => main.current!.focus({ preventScroll: true }), []);
  return (
    <main ref={main} tabIndex={0} aria-labelledby="page-title" className="relative mb-25 min-h-0 flex-1 overflow-y-auto px-8 pt-2 pb-10 mask-b-from-[calc(100%-2rem)] [--focus-offset:-4px] [scrollbar-color:var(--color-line)_transparent] max-md:px-4">
      <div className="@container mx-auto max-w-166 animate-rise">
        <a href={back} className="-ml-3 flex min-h-11 w-fit items-center gap-2 rounded-xl px-3 text-soft hover:bg-panel/60 hover:text-ink"><Icon name="back" />Back</a>
        <h1 id="page-title" className="mt-1 text-[30px]/[1.2] font-bold tracking-[-0.01em] max-md:text-[25px]">{title}</h1>
        {notice && <div className="mt-5">{notice}</div>}
        {children}
      </div>
    </main>
  );
}
