import { type MouseEvent, type ReactNode, type Ref, useEffect, useState } from 'react';
import { Icon } from './icons.tsx';

interface ButtonProps {
  onClick?: (event: MouseEvent) => void;
  children: ReactNode;
  label?: string;  // for screen readers, if the text alone doesn't say enough
}

// For what stands below an answer.
export function QuietButton({ ref, onClick, children, label }: ButtonProps & { ref?: Ref<HTMLButtonElement> }) {
  return (
    <button ref={ref} type="button" onClick={onClick} aria-label={label} className="flex min-h-8 items-center gap-1.5 rounded-[2px] px-2 text-[14.5px] text-soft hover:bg-panel hover:text-ink max-md:min-h-11">
      {children}
    </button>
  );
}

const lamp = 'flex min-h-11 shrink-0 items-center justify-center gap-2 rounded-[1px] bg-lamp px-4 font-bold text-on-lamp inset-ring-[1.5px] inset-ring-on-lamp/55 enabled:hover:bg-bright-lamp enabled:active:translate-y-px disabled:bg-transparent disabled:font-semibold disabled:text-soft disabled:inset-ring-line';

// For the one thing to do next. It looks like a lit window.
export function LampButton({ onClick, children, submit = false, disabled = false }: ButtonProps & { submit?: boolean; disabled?: boolean }) {
  return <button type={submit ? 'submit' : 'button'} onClick={onClick} disabled={disabled} className={lamp}>{children}</button>;
}

export function PlainButton({ onClick, children }: ButtonProps) {
  return (
    <button type="button" onClick={onClick} className="flex min-h-11 shrink-0 items-center gap-2 rounded-[1px] px-4 font-semibold inset-ring-[1.5px] inset-ring-line hover:inset-ring-ink">
      {children}
    </button>
  );
}

export function CopyButton({ text, label }: { text: string; label?: string }) {
  const [state, setState] = useState<'ready' | 'copied' | 'failed'>('ready');
  useEffect(() => {
    if (state === 'ready') return;
    const timer = setTimeout(() => setState('ready'), 1500);
    return () => clearTimeout(timer);
  }, [state]);
  const copy = () => navigator.clipboard.writeText(text).then(() => setState('copied'), () => setState('failed'));
  return (
    <QuietButton onClick={copy} label={state === 'ready' ? label : undefined}>
      <Icon name={state === 'copied' ? 'done' : 'copy'} />
      {{ ready: 'Copy', copied: 'Copied', failed: "Couldn't copy" }[state]}
    </QuietButton>
  );
}
