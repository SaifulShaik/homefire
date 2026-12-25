import { useEffect, useRef, useState } from 'react';
import { PlainButton } from './buttons.tsx';

interface Props {
  title: string;
  text: string;
  action: string;
  onConfirm: () => Promise<void>;
  onDone: () => void;  // after it is closed. The button that led here may be gone, so this can move the focus
  onClose: () => void;
}

// Asks before something is gone for good. It stays open if that doesn't work, and says why.
export function ConfirmDialog({ title, text, action, onConfirm, onDone, onClose }: Props) {
  const dialog = useRef<HTMLDialogElement>(null);
  const [problem, setProblem] = useState<string | null>(null);
  useEffect(() => dialog.current!.showModal(), []);
  const close = () => dialog.current!.close();
  const confirm = async () => {
    try {
      await onConfirm();
    } catch (error) {
      return setProblem((error as Error).message);
    }
    close();
    onDone();
  };
  return (
    <dialog ref={dialog} onClose={onClose} onClick={(event) => { if (event.target === dialog.current) close(); }} aria-labelledby="confirm-title" aria-describedby="confirm-text"
      className="m-auto w-[min(27rem,calc(100vw-2rem))] animate-rise rounded-2xl bg-panel text-ink inset-ring-[1.5px] inset-ring-line backdrop:bg-shade">
      <div className="p-5">
        <h2 id="confirm-title" className="text-xl font-bold">{title}</h2>
        <p id="confirm-text" className="mt-2 wrap-anywhere">{text}</p>
        {problem && <p role="alert" className="mt-2 font-bold">It couldn't be deleted. {problem}</p>}
        <div className="mt-5 flex flex-wrap justify-end gap-3">
          <PlainButton onClick={close}>Keep it</PlainButton>
          <button type="button" onClick={confirm} className="min-h-11 rounded-xl bg-ink px-4 font-bold text-panel hover:bg-soft">{action}</button>
        </div>
      </div>
    </dialog>
  );
}
