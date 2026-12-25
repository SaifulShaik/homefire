import { type ReactNode, type Ref, useRef, useState } from 'react';
import { LampButton } from '../parts/buttons.tsx';
import { Icon } from '../parts/icons.tsx';
import { Notice } from '../parts/Notice.tsx';
import { TextField } from './TextField.tsx';

interface Props {
  field: Ref<HTMLTextAreaElement>;
  text: string;
  onText: (text: string) => void;
  onSend: (text: string) => Promise<void>;
  onStop: () => void;
  isReady: boolean;    // the engine can answer
  isWriting: boolean;  // this chat is being answered
  notice: ReactNode;
}

export function MessageBox({ field, text, onText, onSend, onStop, isReady, isWriting, notice }: Props) {
  const isSending = useRef(false);  // a second press of Enter must not send the question twice
  const [problem, setProblem] = useState<string | null>(null);
  const canSend = isReady && !isWriting && text.trim() !== '';
  const send = async () => {
    if (!canSend || isSending.current) return;
    isSending.current = true;
    setProblem(null);
    try {
      await onSend(text);
    } catch (error) {
      setProblem((error as Error).message);
    }
    isSending.current = false;
  };
  return (
    <form onSubmit={(event) => { event.preventDefault(); void send(); }} className="mx-auto flex w-full max-w-166 flex-col gap-2 pt-1 pb-3.5 max-md:px-4">
      {notice ?? (problem && <Notice>{problem}</Notice>)}
      <div className="flex items-end rounded-[2px] border-[3px] border-trim bg-panel p-[5px] shadow-[0_6px_18px_rgb(5_25_40/0.16)] outline-[1.5px] outline-line focus-within:outline-3 focus-within:outline-focus">
        <TextField ref={field} value={text} onChange={onText} onSend={send} aria-label="Your message" placeholder="Ask something" className="flex-1 px-[11px] py-[9px] placeholder:text-soft" />
        {isWriting
          // The button to send turns into this one. A double-click must not stop what its first click has started.
          ? <LampButton key="stop" onClick={(event) => { if (event.detail < 2) onStop(); }}><Icon name="stop" />Stop</LampButton>
          : <LampButton key="send" submit disabled={!canSend}>Send<Icon name="send" /></LampButton>}
      </div>
      <p className="text-center text-[13.5px] text-soft">Answers can be wrong, so check what matters. Shift+Enter makes a new line.</p>
    </form>
  );
}
