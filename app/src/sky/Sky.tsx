import { type PointerEvent, type RefObject, useEffect, useImperativeHandle, useMemo, useRef, useState } from 'react';
import { addressOf } from '../address.ts';
import type { State } from '../chat/chats.ts';
import { useIsCalm } from '../parts/media.ts';
import type { Theme } from '../parts/theme.ts';
import { chats } from '../store.ts';
import { ideas } from './ideas.ts';
import { type Constellation, type Scene, SkyPainter } from './painter.ts';
import { colorOf, linksBetween, placesOf, shapeOf } from './world.ts';

export interface SkyHandle { launch: (from: DOMRect, to: string) => void }

interface Props {
  ref: RefObject<SkyHandle | null>;
  state: State;
  open: string | null;
  near: string | null;
  onNear: (id: string | null) => void;
  onIdea: (text: string) => void;
  theme: Theme;
  room: RefObject<HTMLElement | null>;  // the part of the window where the constellations are
  quiet: RefObject<HTMLElement | null>[];  // the parts where people read
}

// How large a star is for this many letters. A page of text is as bright as it gets.
const sizeOf = (letters: number) => Math.min(1, Math.log2(1 + letters / 40) / 6);

const areaOf = (element: HTMLElement | null) => {
  const { x, y, width, height } = element?.getBoundingClientRect() ?? new DOMRect();
  return { x, y, width, height };
};

// In steps, because the chats look for new places whenever it changes.
const aspectOfSky = () => Math.round(((innerWidth - (innerWidth < 768 ? 0 : 288)) / Math.max(200, innerHeight - 280)) * 4) / 4;

// Everything behind the app. Names are links on top of the picture. They can only be used with the mouse, because
// the list of chats has all of them too.
export function Sky({ ref, state: { list, texts, conversations }, open, near, onNear, onIdea, theme, room, quiet }: Props) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const painter = useRef<SkyPainter>(null);
  const labels = useRef(new Map<string, HTMLElement>()).current;
  const isCalm = useIsCalm();
  const calm = useRef(isCalm);
  calm.current = isCalm;
  const [isMoved, setIsMoved] = useState(false);
  const [aspect, setAspect] = useState(aspectOfSky);

  // The sky needs to know what was said, to find out which chats belong together.
  useEffect(() => { if (list?.length) void chats.loadTexts(); }, [list]);

  // Links and places only change with what was asked, not with every word of an answer.
  const map = useMemo(() => {
    if (!list) return null;
    if (list.length === 0) {
      const links = ideas.map(({ id }, i) => ({ from: id, to: ideas[(i + 1) % ideas.length]!.id, word: '' }));
      return { links, places: placesOf(ideas.map(({ id }) => id), links, aspect) };
    }
    const oldestFirst = [...list].sort((a, b) => a.created - b.created);
    const links = linksBetween(oldestFirst.map(({ id, title }) => ({ id, asked: `${title} ${texts[id]?.asked ?? ''}`, said: texts[id]?.said ?? '' })));
    return { links, places: placesOf(oldestFirst.map(({ id }) => id), links, aspect) };
  }, [list, texts, aspect]);

  const scene = useMemo<Scene>(() => {
    const constellations: Constellation[] = [];
    let busy: string | null = null;
    for (const [id, place] of map?.places ?? []) {
      const idea = ideas.find((idea) => idea.id === id);
      let lengths = idea ? idea.stars : texts[id]?.lengths ?? [40, 400];
      const conversation = conversations[id];
      if (conversation) {
        const { messages, writing } = conversation;
        lengths = messages.filter(({ role }) => role !== 'system').map(({ content }) => content.length);
        if (writing) {
          lengths.push(writing.content.length);
          if (!busy || id === open) busy = id;
        }
      }
      constellations.push({ id, place, color: colorOf(id), points: shapeOf(id, Math.max(1, lengths.length)), sizes: lengths.slice(0, 60).map(sizeOf), isIdea: !!idea });
    }
    return { constellations, links: map?.links ?? [], open, near, busy };
  }, [map, texts, conversations, open, near]);

  // This has to wait until the other parts of the page are there, because it measures them.
  useEffect(() => {
    const made = painter.current = new SkyPainter(canvas.current!, labels, () => calm.current);
    const measure = () => {
      made.resize(innerWidth, innerHeight);
      setAspect(aspectOfSky());
      made.setAreas(areaOf(room.current), quiet.map(({ current }) => areaOf(current)).filter(({ width }) => width > 0));
    };
    const sizes = new ResizeObserver(measure);
    for (const { current } of [room, ...quiet]) if (current) for (const element of [current, current.parentElement!]) sizes.observe(element);
    const onMove = (event: globalThis.PointerEvent) => made.look(event.clientX, event.clientY);
    measure();
    addEventListener('resize', measure);
    addEventListener('pointermove', onMove);
    return () => {
      sizes.disconnect();
      removeEventListener('resize', measure);
      removeEventListener('pointermove', onMove);
      made.stop();
    };
    // The page keeps these elements for as long as it is open.
  }, []);

  useEffect(() => painter.current!.recolor(), [theme]);
  useEffect(() => painter.current!.setScene(scene), [scene]);  // after the names are in the page
  useEffect(() => painter.current!.wake(), [isCalm]);
  useEffect(() => setIsMoved(false), [open]);
  const written = open && conversations[open]?.writing?.content.length;
  useEffect(() => { if (written) painter.current!.pulse(); }, [written]);
  useImperativeHandle(ref, () => ({ launch: ({ x, y, width }, to) => painter.current!.launch({ x: x + width / 2, y }, to) }), []);

  const linked = useMemo(() => new Map(scene.links.flatMap(({ from, to, word }) => (from === open ? [[to, word]] : to === open ? [[from, word]] : []) as [string, string][])), [scene.links, open]);
  const names = map ? (list!.length === 0 ? ideas : list!).filter(({ id }) => !open || linked.has(id)) : [];

  // Dragging moves the whole sky, and the wheel comes closer. In an open chat, the camera stays with it.
  const grip = useRef<{ x: number; y: number; far: boolean } | null>(null);
  const onDown = (event: PointerEvent) => { if (!open && event.button === 0) grip.current = { x: event.clientX, y: event.clientY, far: false }; };
  const onDrag = (event: PointerEvent<HTMLElement>) => {
    const from = grip.current;
    if (!from) return;
    const [x, y] = [event.clientX - from.x, event.clientY - from.y];
    if (!from.far && Math.hypot(x, y) < 5) return;
    if (!from.far) event.currentTarget.setPointerCapture(event.pointerId);
    grip.current = { x: event.clientX, y: event.clientY, far: true };
    painter.current!.drag(x, y);
    setIsMoved(true);
  };
  const onWheel = (deltaY: number) => {
    if (open) return;
    painter.current!.zoomBy(Math.exp(-deltaY * 0.0022));
    setIsMoved(true);
  };

  return (
    <>
      <canvas ref={canvas} aria-hidden="true" className="pointer-events-none absolute inset-0 -z-10 size-full" />
      <div aria-hidden="true" onPointerDown={onDown} onPointerMove={onDrag} onPointerUp={() => { grip.current = null; }} onPointerCancel={() => { grip.current = null; }}
        onWheel={(event) => onWheel(event.deltaY)} className={`absolute inset-0 touch-none overflow-hidden ${open ? 'pointer-events-none' : 'cursor-grab active:cursor-grabbing'}`}>
        {names.map((chat) => {
          const inside = (
            <span className={`absolute top-0 left-0 flex w-max max-w-52 flex-col items-center px-1.5 text-center text-[14.5px]/[1.3] transition-opacity max-md:max-w-35 max-md:text-[13px]/[1.25] duration-300 ${near === chat.id ? 'text-ink' : 'text-soft'}`}>
              <span className="line-clamp-2 font-semibold wrap-anywhere">{chat.title}</span>
              {linked.get(chat.id) && <span className="text-[13px] font-medium text-link-text">also about {linked.get(chat.id)}</span>}
            </span>
          );
          const shared = { ref: (element: HTMLElement | null) => void (element ? labels.set(chat.id, element) : labels.delete(chat.id)), tabIndex: -1, draggable: false, onPointerEnter: () => onNear(chat.id), onPointerLeave: () => onNear(null),
            className: 'pointer-events-auto absolute top-0 left-0 size-[calc(2*var(--reach))] cursor-pointer rounded-full' };
          return 'stars' in chat
            ? <button key={chat.id} type="button" {...shared} onClick={() => onIdea(chat.title)}>{inside}</button>
            : <a key={chat.id} href={addressOf(chat.id)} {...shared} onClick={() => onNear(null)}>{inside}</a>;
        })}
      </div>
      {isMoved && !open && (
        <button type="button" onClick={() => { painter.current!.showAll(); setIsMoved(false); }} className="absolute top-18 right-5 z-1 min-h-11 rounded-full bg-panel px-4 text-[14.5px] font-semibold inset-ring-[1.5px] inset-ring-line hover:inset-ring-ink">
          Show the whole sky
        </button>
      )}
    </>
  );
}
