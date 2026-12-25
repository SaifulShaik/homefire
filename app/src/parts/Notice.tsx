import type { ReactNode } from 'react';
import { BoardedWindow } from './drawings.tsx';

// Tells that something went wrong, and what can be done about it.
export function Notice({ children, action }: { children: ReactNode; action?: ReactNode }) {
  return (
    <div role="alert" className="flex flex-wrap items-center gap-x-4 gap-y-3 rounded-[2px] border-[3px] border-trim bg-panel px-4 py-3 outline-[1.5px] outline-line">
      <BoardedWindow />
      <div className="min-w-0 flex-1 basis-60 wrap-anywhere">{children}</div>
      {action}
    </div>
  );
}
