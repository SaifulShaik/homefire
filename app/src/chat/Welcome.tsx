import { Window } from '../parts/drawings.tsx';

// A new chat. Its window lights up with the first letter.
export function Welcome({ hasText }: { hasText: boolean }) {
  return (
    <main className="grid min-h-0 flex-1 place-content-center justify-items-center gap-5 overflow-y-auto px-8 py-6 text-center">
      <Window light={hasText ? 'on' : 'off'} className="h-[120px] w-[104px] drop-shadow-[0_4px_12px_rgb(5_25_40/0.22)]" />
      <h1 className="text-[28px]/[1.25] font-bold text-balance">What would you like to know?</h1>
    </main>
  );
}
