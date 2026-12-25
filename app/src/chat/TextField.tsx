import { type ComponentProps, type KeyboardEvent, useImperativeHandle, useLayoutEffect, useRef } from 'react';

type Props = Omit<ComponentProps<'textarea'>, 'onChange'> & { value: string; onChange: (text: string) => void; onSend: () => void };

// A text field that grows with its text. Enter sends, and Shift+Enter makes a new line.
export function TextField({ ref, value, onChange, onSend, className = '', onKeyDown, ...others }: Props) {
  const field = useRef<HTMLTextAreaElement>(null);
  useImperativeHandle(ref, () => field.current!);
  useLayoutEffect(() => {
    const element = field.current!;
    element.style.height = 'auto';
    element.style.height = `${element.scrollHeight}px`;
  }, [value]);
  const onKey = (event: KeyboardEvent<HTMLTextAreaElement>) => {
    onKeyDown?.(event);
    // While somebody picks a letter in Japanese or Chinese, Enter belongs to that. Safari only says so with 229.
    const picking = event.nativeEvent.isComposing || event.keyCode === 229;
    if (event.key !== 'Enter' || event.shiftKey || picking) return;
    event.preventDefault();
    onSend();
  };
  return (
    <textarea ref={field} rows={1} value={value} onChange={(event) => onChange(event.target.value)} onKeyDown={onKey}
      className={`block max-h-50 min-w-0 resize-none outline-none ${className}`} {...others} />
  );
}
