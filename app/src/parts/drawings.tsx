import { colorOf, shapeOf } from '../sky/world.ts';

// The mark of Homefire: five stars that make a house, and the fire in it.
export function Mark({ className = 'size-8' }: { className?: string }) {
  return (
    <svg className={`shrink-0 ${className}`} viewBox="0 0 32 32" aria-hidden="true">
      <path className="fill-none stroke-current opacity-60" strokeWidth="1.3" d="M16 4.5 27 13l-2.5 14h-17L5 13z" />
      <g className="fill-current"><circle cx="16" cy="4.5" r="2" /><circle cx="27" cy="13" r="1.6" /><circle cx="24.5" cy="27" r="2" /><circle cx="7.5" cy="27" r="1.5" /><circle cx="5" cy="13" r="2" /></g>
      <path className="fill-ember" d="M16 11.5c.7 3.6 2 4.9 5.6 5.6-3.6.7-4.9 2-5.6 5.6-.7-3.6-2-4.9-5.6-5.6 3.6-.7 4.9-2 5.6-5.6z" />
    </svg>
  );
}

export type Light = 'on' | 'off' | 'working';

const fills = ['fill-star-0', 'fill-star-1', 'fill-star-2', 'fill-star-3', 'fill-star-4'];

// The same constellation that stands for a chat in the sky. For a long chat, only its latest stars.
export function Figure({ id, messages, light, className = 'size-8.5' }: { id: string; messages: number; light: Light; className?: string }) {
  const points = shapeOf(id, Math.max(1, messages)).slice(-9);
  const xs = points.map(({ x }) => x), ys = points.map(({ y }) => y);
  const [left, top, width, height] = [Math.min(...xs), Math.min(...ys), Math.max(...xs) - Math.min(...xs), Math.max(...ys) - Math.min(...ys)];
  const scale = 26 / Math.max(width, height, 1.5);
  const at = points.map(({ x, y }) => ({ x: 17 + (x - left - width / 2) * scale, y: 17 + (y - top - height / 2) * scale }));
  return (
    <svg className={`shrink-0 ${className} ${light === 'working' ? 'animate-breathe' : ''}`} viewBox="0 0 34 34" aria-hidden="true">
      <polyline points={at.map(({ x, y }) => `${x.toFixed(1)},${y.toFixed(1)}`).join(' ')} className={`fill-none ${light === 'off' ? 'stroke-sky-ink opacity-45' : 'stroke-ember opacity-90'}`} strokeWidth="1.2" />
      {at.map(({ x, y }, i) => <circle key={i} cx={x} cy={y} r={i === at.length - 1 ? 2.7 : 1.9} className={light === 'off' ? fills[colorOf(id)] : 'fill-ember'} />)}
    </svg>
  );
}

// The sign for a problem: a triangle of stars whose last line is broken.
export function BrokenFigure() {
  return (
    <svg className="size-8.5 shrink-0" viewBox="0 0 34 34" aria-hidden="true">
      <path className="fill-none stroke-ember" strokeWidth="1.8" d="M17 5 4.5 27.5h9M17 5l12.5 22.5h-8" />
      <path className="fill-none stroke-ink" strokeWidth="2.4" strokeLinecap="round" d="M17 14v5.5M17 23.6v.1" />
      <g className="fill-ember"><circle cx="17" cy="5" r="2.8" /><circle cx="4.5" cy="27.5" r="2.8" /><circle cx="29.5" cy="27.5" r="2.8" /></g>
    </svg>
  );
}
