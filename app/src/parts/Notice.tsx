import type { ReactNode } from 'react';
import { BrokenFigure } from './drawings.tsx';

// Tells that something went wrong, and what can be done about it.
export function Notice({ children, action }: { children: ReactNode; action?: ReactNode }) {
  return (
    <div role="alert" className="flex flex-wrap items-center gap-x-4 gap-y-3 rounded-2xl bg-panel px-4 py-3 inset-ring-[1.5px] inset-ring-line">
      <BrokenFigure />
      <div className="min-w-0 flex-1 basis-60 wrap-anywhere">{children}</div>
      {action}
    </div>
  );
}
