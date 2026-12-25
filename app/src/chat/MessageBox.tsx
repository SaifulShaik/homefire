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
  hint: string | null;  // why nothing can be sent, if that will pass by itself
}

export function MessageBox({ field, text, onText, onSend, onStop, isReady, isWriting, notice, hint }: Props) {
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
    <form onSubmit={(event) => { event.preventDefault(); void send(); }} className="mx-auto flex w-full max-w-174 flex-col gap-2 px-4 pt-1 pb-3">
      {notice ?? (problem && <Notice>{problem}</Notice>)}
      <div className="flex items-end rounded-[18px] bg-panel p-2 shadow-[0_14px_40px_rgb(3_8_24/0.45)] outline-[1.5px] outline-line focus-within:outline-3 focus-within:outline-focus">
        <TextField ref={field} value={text} onChange={onText} onSend={send} aria-label="Your message" placeholder="Ask something" className="flex-1 px-3 py-[9px] placeholder:text-soft" />
        {isWriting
          // The button to send turns into this one. A double-click must not stop what its first click has started.
          ? <LampButton key="stop" onClick={(event) => { if (event.detail < 2) onStop(); }}><Icon name="stop" />Stop</LampButton>
          : <LampButton key="send" submit disabled={!canSend}>Send<Icon name="send" /></LampButton>}
      </div>
      <p className="text-center text-[13.5px] text-on-planet">{hint ?? 'Everything stays on this computer. Answers can be wrong. Shift+Enter makes a new line.'}</p>
    </form>
  );
}
