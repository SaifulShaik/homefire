// The house. One window of it stands for a chat.

export type Light = 'on' | 'off' | 'flickering';
const glass = { on: 'fill-lamp', off: 'fill-glass', flickering: 'animate-flicker fill-lamp' };

function Panes({ light }: { light: Light }) {
  return (
    <>
      <rect className="fill-trim" width="26" height="30" rx="1" />
      <path className={glass[light]} d="M3 3h9v11H3zM14 3h9v11h-9zM3 16h9v11H3zM14 16h9v11h-9z" />
    </>
  );
}

export function Window({ light, className = 'h-[30px] w-[26px]' }: { light: Light; className?: string }) {
  return <svg className={`shrink-0 ${className}`} viewBox="0 0 26 30" aria-hidden="true"><Panes light={light} /></svg>;
}

// The sign for a problem. The usual red would look like a part of the house.
export function BoardedWindow() {
  return (
    <svg className="h-[30px] w-[26px] shrink-0 overflow-visible" viewBox="0 0 26 30" aria-hidden="true">
      <rect className="fill-glass stroke-ink" x="1" y="1" width="24" height="28" rx="1" strokeWidth="2" />
      <g className="fill-lamp stroke-on-lamp" strokeWidth="1.2">
        <rect x="-3" y="12" width="32" height="6" transform="rotate(32 13 15)" />
        <rect x="-3" y="12" width="32" height="6" transform="rotate(-32 13 15)" />
      </g>
    </svg>
  );
}

// The chimney smokes while the engine works.
export function Roof({ smoking }: { smoking: boolean }) {
  return (
    <svg className="-mb-px block w-full shrink-0 overflow-visible" viewBox="0 0 296 104" aria-hidden="true">
      {smoking && (
        <g className="fill-smoke opacity-60">
          <circle className="animate-smoke" cx="224" cy="14" r="5" />
          <circle className="animate-smoke [animation-delay:-0.9s]" cx="224" cy="14" r="7" />
          <circle className="animate-smoke [animation-delay:-1.8s]" cx="224" cy="14" r="6" />
        </g>
      )}
      <path className="fill-brick" d="M213 24h22v44h-22z" />
      <path className="fill-roof" d="M210 20h28v7h-28z" />
      <path className="fill-wall" d="M14 104 148 27l134 77z" />
      <path className="fill-roof" d="M148 8l148 85v11h-13L148 26 13 104H0V93z" />
      <path className="fill-trim" d="M13 104 148 26l135 78h-11L148 33 24 104z" />
      <g transform="translate(135 60)"><Panes light="off" /></g>
    </svg>
  );
}
