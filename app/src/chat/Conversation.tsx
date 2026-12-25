import { Fragment, memo, useEffect, useMemo } from 'react';
import { chats } from '../store.ts';
import { PlainButton } from '../parts/buttons.tsx';
import { Icon } from '../parts/icons.tsx';
import { Notice } from '../parts/Notice.tsx';
import type { Conversation as Content } from './chats.ts';
import { Exchange } from './Exchange.tsx';
import { exchangesOf } from './exchanges.ts';
import { useFollow } from './useFollow.ts';

interface Props {
  chat: string;
  title: string;
  content: Content;
  isReady: boolean;    // the engine can answer
  isRunning: boolean;  // it can at least save
}

export const Conversation = memo(function Conversation({ chat, title, content, isReady, isRunning }: Props) {
  const { messages, writing, problem, unsaved } = content;
  const { box, atEnd, jump } = useFollow<HTMLElement>();
  const exchanges = useMemo(() => exchangesOf(messages), [messages]);

  // Somebody who asks wants to see the answer, wherever they were before.
  const isWriting = writing !== null;
  useEffect(() => { if (isWriting) jump(); }, [isWriting, jump]);

  // The model only sees the chat from here on.
  const dropped = (writing ?? messages.findLast((message) => message.role === 'assistant'))?.dropped_messages;
  const firstSeen = dropped ? dropped + (messages[0]?.role === 'system' ? 1 : 0) : null;

  return (
    <div className="relative min-h-0 flex-1">
      <main ref={box} tabIndex={0} aria-label="Conversation" className="h-full overflow-y-auto px-8 pt-2 pb-6 [--focus-offset:-4px] [scrollbar-color:var(--color-line)_transparent] max-md:px-4">
        <div className="mx-auto flex max-w-166 flex-col gap-10">
          <h1 className="sr-only">{title}</h1>
          {exchanges.map(({ index, question, answer }, i) => {
            const isLast = i === exchanges.length - 1;
            return (
              <Fragment key={index}>
                {index === firstSeen && <p className="flex items-center gap-4 text-center text-[14.5px] text-soft before:h-[1.5px] before:flex-1 before:bg-line after:h-[1.5px] after:flex-1 after:bg-line">The model no longer sees what is above this line</p>}
                <Exchange chat={chat} index={index} question={question} answer={isLast && writing ? writing : answer} isLast={isLast} isWriting={isLast && isWriting}
                  problem={isLast ? problem : null} canAsk={isReady && !isWriting} />
              </Fragment>
            );
          })}
          {unsaved && isRunning && <Notice action={<PlainButton onClick={() => chats.saveAgain()}>Save again</PlainButton>}>The latest messages aren't saved. {unsaved}</Notice>}
        </div>
      </main>
      {!atEnd && (
        <button type="button" onClick={jump} className="absolute bottom-3 left-1/2 flex min-h-11 -translate-x-1/2 items-center gap-2 rounded-[2px] border-[3px] border-trim bg-panel px-4 font-semibold shadow-[0_6px_18px_rgb(5_25_40/0.25)] outline-[1.5px] outline-line hover:underline hover:underline-offset-4 focus-visible:outline-3 focus-visible:outline-focus">
          Jump to latest<Icon name="down" />
        </button>
      )}
    </div>
  );
});
