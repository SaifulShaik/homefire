import { useEffect, useRef } from 'react';

// Closing a field removes what had the focus, and the keyboard would have to start over at the top of the page.
// This gives the focus back to the button that had opened the field.
export function useReturnFocus(isOpen: boolean) {
  const button = useRef<HTMLButtonElement>(null);
  const wasOpen = useRef(false);
  useEffect(() => {
    if (wasOpen.current && !isOpen && document.activeElement === document.body) button.current?.focus();
    wasOpen.current = isOpen;
  }, [isOpen]);
  return button;
}
