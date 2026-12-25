// Home: the edge of a planet at the bottom of the window. Its air glows warmer while somebody types, and most while
// the model works.
export function Horizon({ warmth }: { warmth: 'calm' | 'typing' | 'working' }) {
  return (
    <div aria-hidden="true" className="pointer-events-none absolute inset-0 -z-10 overflow-hidden [--rise:92px]">
      <div className="planet planet-air" />
      <div className={`planet transition-opacity duration-700 ${warmth === 'calm' ? 'opacity-0' : warmth === 'typing' ? 'opacity-45' : 'opacity-100'}`}>
        <div className={`planet-fire size-full rounded-full ${warmth === 'working' ? 'animate-breathe' : ''}`} />
      </div>
      <div className="planet bg-linear-[to_bottom,var(--color-land),var(--color-planet)_70px]" />
    </div>
  );
}
