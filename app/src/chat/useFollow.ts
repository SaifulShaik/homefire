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
    const left = () => element.scrollHeight - element.clientHeight - element.scrollTop;
    const show = () => setAtEnd(following.current || left() < 8);
    const onScroll = () => {
      const now = element.scrollTop;
      // The smallest step up counts, or the next word would pull a slow finger back down. A text that gets shorter
      // moves the view up too, but leaves it at the very end. Being away from the end says nothing by itself: the
      // text can grow faster than the view follows.
      if (now < before) following.current = left() < 1;
      else if (left() < 8) following.current = true;
      before = now;
      show();
    };
    const sizes = new ResizeObserver(() => {
      if (following.current) element.scrollTop = element.scrollHeight;
      show();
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
