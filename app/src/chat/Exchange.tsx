import { memo, useState } from 'react';
import type { Answer, Question } from '../engine/api.ts';
import { chats } from '../store.ts';
import { CopyButton, LampButton, PlainButton, QuietButton } from '../parts/buttons.tsx';
import { Icon } from '../parts/icons.tsx';
import { Notice } from '../parts/Notice.tsx';
import { Window } from '../parts/drawings.tsx';
import { useReturnFocus } from '../parts/useReturnFocus.ts';
import { Markdown } from './Markdown.tsx';
import { TextField } from './TextField.tsx';

interface Props {
  chat: string;
  index: number;
  question: Question | null;
  answer: Answer | null;
  isWriting: boolean;       // `answer` is still growing
  isLast: boolean;
  problem: string | null;   // why there is no complete answer
  canAsk: boolean;          // the engine is ready, and this chat isn't being answered
}

export const Exchange = memo(function Exchange({ chat, index, question, answer, isWriting, isLast, problem, canAsk }: Props) {
  const [editing, setEditing] = useState(false);
  const editButton = useReturnFocus(editing);
  const isMissing = isLast && !isWriting && question?.role === 'user' && !answer;
  const failed = answer?.finish_reason === 'failed' && !isWriting;
  // After trying again in vain, the old answer is still there, and so is the reason.
  const reason = isLast && !isWriting ? problem : null;
  const tryAgain = isLast && canAsk && <LampButton onClick={() => chats.tryAgain(chat)}><Icon name="again" />Try again</LampButton>;
  return (
    <article className="relative">
      {question?.role === 'system' && <p className="text-soft whitespace-pre-wrap wrap-anywhere">Instructions for the model: {question.content}</p>}
      {question?.role === 'user' && (editing
        ? <Editor chat={chat} index={index} text={question.content} replacesMore={!isLast} canAsk={canAsk} onClose={() => setEditing(false)} />
        : (
          <h2 className="mb-4 w-fit max-w-full rounded-[2px] border-[3px] border-trim bg-lamp px-[15px] py-[9px] font-semibold whitespace-pre-wrap text-on-lamp wrap-anywhere shadow-[0_2px_6px_rgb(5_25_40/0.22)]">
            {question.content}
          </h2>
        ))}
      {answer && (
        <div className="relative">
          {isWriting && <span className="absolute bottom-0 -left-11 max-lg:hidden"><Window light="flickering" /></span>}
          <Markdown text={answer.content} unfinished={isWriting} />
          {isWriting && !answer.content && <p className="mt-3 animate-late text-soft">The model reads the whole chat before it answers.</p>}
          {!isWriting && !answer.content.trim() && <p className="text-soft">The model had nothing to say.</p>}
        </div>
      )}
      {(isMissing || failed || reason) && (
        <div className={answer ? 'mt-4' : ''}>
          <Notice action={tryAgain}>{reason ?? (failed ? 'Something went wrong before this answer was complete.' : 'This question has no answer yet.')}</Notice>
        </div>
      )}
      {!isWriting && !editing && (
        <footer className="mt-2.5 flex flex-wrap items-center justify-between gap-x-5 gap-y-1 text-[14.5px] text-soft">
          {answer && <Numbers answer={answer} />}
          <div className="-mr-2 ml-auto flex gap-1 max-md:mr-auto max-md:-ml-2">
            {answer?.content && <CopyButton text={answer.content} label="Copy answer" />}
            {isLast && canAsk && answer && !failed && !reason && <QuietButton onClick={() => chats.tryAgain(chat)}><Icon name="again" />Try again</QuietButton>}
            {question?.role === 'user' && canAsk && <QuietButton ref={editButton} onClick={() => setEditing(true)} label="Edit question"><Icon name="edit" />Edit</QuietButton>}
          </div>
        </footer>
      )}
    </article>
  );
});

function Numbers({ answer }: { answer: Answer }) {
  const { completion_tokens: tokens, tokens_per_second: speed, first_token_seconds: start, finish_reason: reason, dropped_messages: dropped } = answer;
  const number = 'font-bold text-ink tabular-nums';
  return (
    <div className="flex flex-wrap gap-x-4 empty:hidden max-md:gap-x-3 [&>span]:whitespace-nowrap">
      {reason === 'cancelled' && <span>Stopped</span>}
      {tokens !== undefined && <span><b className={number}>{tokens}</b> {tokens === 1 ? 'token' : 'tokens'}</span>}
      {speed ? <span><b className={number}>{speed.toFixed(1)}</b> per second</span> : null}
      {start !== undefined && <span><b className={number}>{start.toFixed(2)} s</b> to the first word</span>}
      {reason === 'length' && <p className="basis-full">The answer was cut off, because it reached its longest length.</p>}
      {dropped ? <p className="basis-full">This chat is too long for the model. It answered without the first {dropped === 1 ? 'message' : `${dropped} messages`}.</p> : null}
    </div>
  );
}

interface EditorProps {
  chat: string;
  index: number;
  text: string;
  replacesMore: boolean;  // there are later questions, and they will be gone
  canAsk: boolean;
  onClose: () => void;
}

function Editor({ chat, index, text, replacesMore, canAsk, onClose }: EditorProps) {
  const [changed, setChanged] = useState(text);
  const [problem, setProblem] = useState<string | null>(null);
  const send = async () => {
    if (!changed.trim() || !canAsk) return;
    try {
      await chats.edit(chat, index, changed);
      onClose();
    } catch (error) {
      setProblem((error as Error).message);
    }
  };
  return (
    <form className="mb-4" onSubmit={(event) => { event.preventDefault(); void send(); }}>
      <div className="rounded-[2px] border-[3px] border-trim bg-lamp font-semibold text-on-lamp caret-on-lamp outline-ink focus-within:outline-3">
        <TextField value={changed} onChange={setChanged} onSend={send} aria-label="Edit your question" autoFocus className="w-full px-[15px] py-[9px]"
          onFocus={({ target }) => target.setSelectionRange(text.length, text.length)} onKeyDown={({ key }) => { if (key === 'Escape') onClose(); }} />
      </div>
      <div className="mt-3 flex flex-wrap items-center justify-end gap-3">
        <p className="flex-1 basis-60 text-[14.5px] text-soft empty:hidden">{problem ?? (replacesMore && 'Everything after this question will be replaced.')}</p>
        <div className="flex gap-3">
          <PlainButton onClick={onClose}>Cancel</PlainButton>
          <LampButton submit disabled={!changed.trim() || !canAsk}>Send<Icon name="send" /></LampButton>
        </div>
      </div>
    </form>
  );
}
