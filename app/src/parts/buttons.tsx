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
    <button ref={ref} type="button" onClick={onClick} aria-label={label} className="flex min-h-8 items-center gap-1.5 rounded-lg px-2 text-[14.5px] text-soft hover:bg-panel hover:text-ink max-md:min-h-11">
      {children}
    </button>
  );
}

const lamp = 'flex min-h-11 shrink-0 items-center justify-center gap-2 rounded-xl bg-lamp px-4 font-bold text-on-lamp transition-transform duration-150 enabled:hover:bg-bright-lamp enabled:active:scale-[0.97] disabled:bg-transparent disabled:font-semibold disabled:text-soft disabled:inset-ring-[1.5px] disabled:inset-ring-line/70';

// For the one thing to do next. It has the color of the fire.
export function LampButton({ onClick, children, submit = false, disabled = false }: ButtonProps & { submit?: boolean; disabled?: boolean }) {
  return <button type={submit ? 'submit' : 'button'} onClick={onClick} disabled={disabled} className={lamp}>{children}</button>;
}

const plain = 'flex min-h-11 shrink-0 items-center justify-center gap-2 rounded-xl px-4 font-semibold inset-ring-[1.5px] inset-ring-line enabled:hover:inset-ring-ember disabled:text-soft disabled:inset-ring-line/50 [a&]:hover:inset-ring-ember';

export function PlainButton({ onClick, children, label, isMain = false, disabled = false }: ButtonProps & { isMain?: boolean; disabled?: boolean }) {
  return <button type="button" onClick={onClick} aria-label={label} disabled={disabled} className={isMain ? lamp : plain}>{children}</button>;
}

export function PlainLink({ to, children }: { to: string; children: ReactNode }) {
  return <a href={to} className={plain}>{children}</a>;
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
