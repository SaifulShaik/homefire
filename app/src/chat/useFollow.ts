import { useCallback, useEffect, useRef, useState } from 'react';

// Keeps the end of a growing text in view, but only for somebody who is at the end. Whoever scrolls up is left
// alone, and `jump` brings them back.
export function useFollow<Box extends HTMLElement>() {
  const box = useRef<Box>(null);
  const following = useRef(true);
  const [atEnd, setAtEnd] = useState(true);

  const jump = useCallback(() => {
    following.current = true;
    setAtEnd(true);
    if (box.current) box.current.scrollTop = box.current.scrollHeight;
  }, []);

  useEffect(() => {
    const element = box.current!;
    let before = element.scrollTop;
    const onScroll = () => {
      const now = element.scrollTop;
      if (element.scrollHeight - element.clientHeight - now < 8) following.current = true;
      // Being away from the end isn't enough: the text can grow faster than the view follows.
      else if (now < before) following.current = false;
      before = now;
      setAtEnd(following.current);
    };
    const sizes = new ResizeObserver(() => {
      if (following.current) element.scrollTop = element.scrollHeight;
    });
    element.addEventListener('scroll', onScroll, { passive: true });
    sizes.observe(element);
    for (const content of element.children) sizes.observe(content);
    return () => {
      element.removeEventListener('scroll', onScroll);
      sizes.disconnect();
    };
  }, []);

  return { box, atEnd, jump };
}
