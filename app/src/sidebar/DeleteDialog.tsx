import { useEffect, useRef, useState } from 'react';
import type { ChatSummary } from '../engine/api.ts';
import { chats } from '../store.ts';
import { PlainButton } from '../parts/buttons.tsx';

interface Props {
  chat: ChatSummary;
  onClose: () => void;
  onDeleted: () => void;
}

export function DeleteDialog({ chat, onClose, onDeleted }: Props) {
  const dialog = useRef<HTMLDialogElement>(null);
  const [problem, setProblem] = useState<string | null>(null);
  useEffect(() => dialog.current!.showModal(), []);
  const close = () => dialog.current!.close();
  const remove = async () => {
    try {
      await chats.delete(chat.id);
      close();
      onDeleted();
    } catch (error) {
      setProblem((error as Error).message);
    }
  };
  return (
    <dialog ref={dialog} onClose={onClose} onClick={(event) => { if (event.target === dialog.current) close(); }} aria-labelledby="delete-title" aria-describedby="delete-text"
      className="m-auto w-[min(27rem,calc(100vw-2rem))] rounded-[2px] border-[3px] border-trim bg-panel text-ink outline-[1.5px] outline-line backdrop:bg-shade">
      <div className="p-5">
        <h2 id="delete-title" className="text-xl font-bold">Delete this chat?</h2>
        <p id="delete-text" className="mt-2 wrap-anywhere">“{chat.title}” will be gone from this computer for good, with all its questions and answers.</p>
        {problem && <p role="alert" className="mt-2 font-bold">It couldn't be deleted. {problem}</p>}
        <div className="mt-5 flex flex-wrap justify-end gap-3">
          <PlainButton onClick={close}>Keep it</PlainButton>
          <button type="button" onClick={remove} className="min-h-11 rounded-[1px] bg-ink px-4 font-bold text-panel hover:bg-soft">Delete chat</button>
        </div>
      </div>
    </dialog>
  );
}
