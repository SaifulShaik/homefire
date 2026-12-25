import type { Model } from '../engine/api.ts';
import type { State } from './about.ts';

const directions = [10, 55, 95, 140, 185, 230, 275, 325];

// Every model is a star, and its room in the sky grows with its size. A model that isn't here is only an outline.
// While it is downloaded, dust falls in and the star grows, as real ones do.
export function ModelStar({ model, state }: { model: Model; state: State }) {
  const size = 36 * Math.cbrt(model.download_bytes / 3.43e9);
  const share = model.downloaded_bytes / model.download_bytes;
  const isHere = state === 'installed' || state === 'loading' || state === 'in use';
  const ring = size + 8;
  return (
    <svg viewBox="-50 -50 100 100" aria-hidden="true" className="size-18 shrink-0 overflow-visible @min-[36rem]:size-26">
      {isHere ? (
        <g className={state === 'in use' ? 'fill-ember' : 'fill-star-0'}>
          <circle r={size * 1.75} className="opacity-12" />
          <circle r={size * 1.35} className="opacity-22" />
          <circle r={size} className={state === 'loading' ? 'animate-breathe' : ''} />
          {state === 'in use' && <path className="opacity-80" d={`M0 ${-size * 2.1}Q${size * 0.16} ${-size * 0.16} ${size * 2.1} 0Q${size * 0.16} ${size * 0.16} 0 ${size * 2.1}Q${-size * 0.16} ${size * 0.16} ${-size * 2.1} 0Q${-size * 0.16} ${-size * 0.16} 0 ${-size * 2.1}z`} />}
        </g>
      ) : (
        <>
          <circle r={size} className="fill-none stroke-soft" strokeWidth="1.3" strokeDasharray="2.5 4" strokeLinecap="round" />
          {share > 0 && <circle r={size * Math.cbrt(share)} className={state === 'downloading' ? 'fill-ember' : 'fill-soft opacity-60'} />}
        </>
      )}
      {state === 'downloading' && (
        <>
          {directions.map((direction, i) => (
            <g key={direction} transform={`rotate(${direction})`}>
              <circle r={i % 3 === 0 ? 1.7 : 1.1} className="animate-gather fill-ember" style={{ animationDelay: `${-i * 0.37}s` }} />
            </g>
          ))}
          <circle r={ring} className="fill-none stroke-line/50" strokeWidth="2" />
          <circle r={ring} pathLength="1" transform="rotate(-90)" className="fill-none stroke-ember transition-[stroke-dashoffset] duration-400 ease-linear" strokeWidth="2.6" strokeDasharray="1" strokeDashoffset={1 - share} />
        </>
      )}
    </svg>
  );
}
