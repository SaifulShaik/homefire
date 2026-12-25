import { memo, useState } from 'react';
import type { Answer, Question } from '../engine/api.ts';
import { addressOfPage } from '../address.ts';
import { chats } from '../store.ts';
import { CopyButton, LampButton, PlainButton, QuietButton } from '../parts/buttons.tsx';
import { Icon } from '../parts/icons.tsx';
import { Notice } from '../parts/Notice.tsx';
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
    <article className="relative animate-rise pl-10 max-md:pl-7">
      {question?.role === 'system' && <p className="text-soft whitespace-pre-wrap wrap-anywhere">Instructions for the model: {question.content}</p>}
      {question?.role === 'user' && (editing
        ? <Editor chat={chat} index={index} text={question.content} replacesMore={!isLast} canAsk={canAsk} onClose={() => setEditing(false)} />
        : (
          <h2 className="relative mb-3.5 text-[19px]/[1.45] font-semibold whitespace-pre-wrap wrap-anywhere">
            {answer && <Line way="to answer" />}
            <Star of="question" />
            {question.content}
          </h2>
        ))}
      {answer && (
        <div className="relative">
          <Line way="along" isLive={isWriting} />
          <Star of="answer" isLive={isWriting} />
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
        <footer className="relative mt-2.5 flex flex-wrap items-center justify-between gap-x-5 gap-y-1 text-[14.5px] text-soft">
          {answer && !isLast && <Line way="to next question" />}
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

// The stars of the chat stand next to its text too, with a line through all of them: questions on the left, answers
// a little to the right.
function Star({ of, isLive = false }: { of: 'question' | 'answer'; isLive?: boolean }) {
  const isQuestion = of === 'question';
  return (
    <svg aria-hidden="true" viewBox="0 0 20 20" className={`absolute size-5 ${isQuestion ? 'top-1 -left-11.5 fill-ember max-md:-left-8.5' : `top-0.5 -left-7.5 max-md:-left-5.5 ${isLive ? 'animate-breathe fill-ember' : 'fill-soft'}`}`}>
      {isQuestion ? <path d="M10 1.5c.9 5.6 2.9 7.6 8.5 8.5-5.6.9-7.6 2.9-8.5 8.5-.9-5.6-2.9-7.6-8.5-8.5 5.6-.9 7.6-2.9 8.5-8.5z" /> : <circle cx="10" cy="10" r="3.6" />}
    </svg>
  );
}

const ways = {
  'to answer': { from: 0, to: 16, size: 'top-5.5 h-[calc(100%+2px)]' },
  along: { from: 16, to: 16, size: 'top-5 h-[calc(100%-0.625rem)]' },
  'to next question': { from: 16, to: 0, size: 'top-0 h-[calc(100%+3.125rem)]' },
};

function Line({ way, isLive = false }: { way: keyof typeof ways; isLive?: boolean }) {
  const { from, to, size } = ways[way];
  return (
    <svg aria-hidden="true" viewBox="0 0 16 100" preserveAspectRatio="none" className={`absolute -left-9 w-4 overflow-visible fill-none max-md:-left-6 max-md:w-2.5 ${size}`}>
      <line x1={from} y1="0" x2={to} y2="100" vectorEffect="non-scaling-stroke" strokeWidth="1.3" className={isLive ? 'animate-stream stroke-ember [stroke-dasharray:4_7]' : 'stroke-line'} />
    </svg>
  );
}

function Numbers({ answer }: { answer: Answer }) {
  const { completion_tokens: tokens, tokens_per_second: speed, first_token_seconds: start, finish_reason: reason, dropped_messages: dropped } = answer;
  const number = 'font-bold text-ink tabular-nums';
  return (
    <div className="flex flex-wrap gap-x-4 empty:hidden max-md:gap-x-3 [&>span]:whitespace-nowrap">
      {reason === 'cancelled' && <span>Stopped</span>}
      {tokens !== undefined && <span><b className={number}>{tokens}</b> {tokens === 1 ? 'token' : 'tokens'}</span>}
      {speed ? <span><b className={number}>{speed.toFixed(1)}</b> per second</span> : null}
      {start !== undefined && <span><b className={number}>{start.toFixed(2)} s</b> to the first word</span>}
      {reason === 'length' && <p className="basis-full">The answer was cut off, because it reached its longest length. <a href={addressOfPage('settings')} className="underline underline-offset-3 hover:text-ink">Change that</a></p>}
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
      <div className="-ml-3.5 rounded-xl bg-panel text-[19px]/[1.45] font-semibold outline-[1.5px] outline-line focus-within:outline-3 focus-within:outline-focus">
        <TextField value={changed} onChange={setChanged} onSend={send} aria-label="Edit your question" autoFocus className="w-full px-3.5 py-2.5"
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
