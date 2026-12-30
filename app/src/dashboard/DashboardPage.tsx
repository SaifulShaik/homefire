import { type ReactNode, useEffect, useRef, useState } from 'react';
import { type Api, type CacheMap, EngineError, type Step } from '../engine/api.ts';
import { LampButton } from '../parts/buttons.tsx';
import { Page } from '../parts/Page.tsx';
import { type TokenAnswer, useAnswers } from './answers.ts';
import { mostSteps, useLive } from './useLive.ts';

const time = (seconds: number | undefined) => (seconds === undefined ? '–' : seconds < 1 ? `${(seconds * 1000).toFixed(seconds < 0.01 ? 1 : 0)} ms` : `${seconds.toFixed(1)} s`);
const percent = (chance: number) => (chance >= 0.995 ? 'over 99%' : chance < 0.01 ? 'under 1%' : `${Math.round(chance * 100)}%`);

function Tile({ name, value, children }: { name: string; value: ReactNode; children: ReactNode }) {
  return (
    <div className="rounded-2xl bg-panel/70 px-4 py-3">
      <dt className="text-[14.5px] text-soft">{name}</dt>
      <dd className="mt-0.5 text-2xl font-bold tabular-nums">{value}</dd>
      <dd className="text-sm text-soft">{children}</dd>
    </div>
  );
}

function Part({ title, about, children }: { title: string; about: string; children: ReactNode }) {
  return (
    <section className="mt-9">
      <h2 className="text-xl font-bold">{title}</h2>
      <p className="mt-1 text-soft">{about}</p>
      <div className="mt-3">{children}</div>
    </section>
  );
}

function Timeline({ steps }: { steps: Step[] }) {
  const longest = Math.max(...steps.map(({ seconds }) => seconds));
  if (steps.length === 0) return <p className="rounded-2xl bg-panel/70 px-4 py-6 text-soft">No steps yet. They appear here as soon as the engine works.</p>;
  return (
    <figure className="rounded-2xl bg-panel/70 p-4">
      <div role="img" aria-label={`The last ${steps.length} steps. The longest took ${time(longest)}.`} className="flex h-28 items-end gap-px">
        {steps.map(({ index, seconds, read }) => (
          <span key={index} className={read > 0 ? 'bg-link' : 'bg-ember'} style={{ height: `${Math.max(3, (seconds / longest) * 100)}%`, width: `${100 / mostSteps}%` }} />
        ))}
      </div>
      <figcaption className="mt-2 flex flex-wrap gap-x-5 text-sm text-soft">
        <span className="flex items-center gap-1.5"><i className="size-2.5 bg-link" />Reading a question</span>
        <span className="flex items-center gap-1.5"><i className="size-2.5 bg-ember" />Writing answers</span>
        <span>The tallest bar took {time(longest)}</span>
      </figcaption>
    </figure>
  );
}

// Neighbouring numbers get colors that are far apart.
const colorOf = (owner: number) => `hsl(${(owner * 137.5) % 360} 70% 60%)`;

function CacheGrid({ cache }: { cache: CacheMap }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const [width, setWidth] = useState(0);
  useEffect(() => {
    const sizes = new ResizeObserver(([entry]) => setWidth(Math.floor(entry!.contentRect.width)));
    sizes.observe(canvas.current!.parentElement!);
    return () => sizes.disconnect();
  }, []);
  const step = cache.total > 1500 ? 8 : 12;
  const columns = Math.max(1, Math.floor(width / step));
  const height = Math.ceil(cache.total / columns) * step;
  useEffect(() => {
    const element = canvas.current!, scale = devicePixelRatio;
    element.width = width * scale;
    element.height = height * scale;
    const draw = element.getContext('2d')!;
    draw.scale(scale, scale);
    const cell = (slot: number) => draw.fillRect((slot % columns) * step, Math.floor(slot / columns) * step, step - 2, step - 2);
    draw.fillStyle = getComputedStyle(element).color;
    draw.globalAlpha = 0.4;
    for (let slot = 0; slot < cache.total; ++slot) cell(slot);
    for (const [slot, owner, kept] of cache.blocks) {
      draw.clearRect((slot % columns) * step, Math.floor(slot / columns) * step, step, step);
      draw.globalAlpha = kept ? 0.5 : 1;
      draw.fillStyle = colorOf(owner);
      cell(slot);
    }
  }, [cache, width, height, columns, step]);
  const kept = cache.blocks.filter(([, , kept]) => kept).length;
  return (
    <div className="rounded-2xl bg-panel/70 p-4">
      <div><canvas ref={canvas} role="img" aria-label="Map of the memory blocks" className="block text-line" style={{ width, height }} /></div>
      <p className="mt-2 text-sm text-soft">{cache.blocks.length - kept} blocks in use, {kept} kept for follow-up questions (paler), {cache.total - cache.blocks.length} free. One block holds {cache.block_tokens} tokens.</p>
    </div>
  );
}

function Tokens({ answers }: { answers: TokenAnswer[] }) {
  const [picked, setPicked] = useState<number | null>(null);
  const answer = answers.find(({ id }) => id === picked);
  if (answers.length === 0) return <p className="rounded-2xl bg-panel/70 px-4 py-6 text-soft">Answers appear here once they are written, until you close this window.</p>;
  const unsure = answer && [...answer.pieces].filter(({ text }) => text.trim()).sort((a, b) => a.chance - b.chance).slice(0, 5);
  return (
    <>
      <ul className="flex flex-col gap-1">
        {answers.map(({ id, question }) => (
          <li key={id}><button type="button" aria-expanded={id === picked} onClick={() => setPicked(id === picked ? null : id)} className={`min-h-11 w-full truncate rounded-xl px-3 text-left hover:bg-panel/70 ${id === picked ? 'bg-panel/70 font-semibold' : ''}`}>{question}</button></li>
        ))}
      </ul>
      {answer && (
        <div className="mt-2 rounded-2xl bg-panel px-4 py-3">
          <p className="leading-8 wrap-anywhere whitespace-pre-wrap">
            {answer.pieces.map(({ text, chance }, i) => <span key={i} title={percent(chance)} className="mr-0.5 rounded-sm" style={{ backgroundColor: `color-mix(in srgb, var(--color-ember) ${Math.round((1 - chance) * 40)}%, transparent)` }}>{text}</span>)}
          </p>
          <p className="mt-2 text-sm text-soft">The stronger the color, the less sure the model was. Least sure of: {unsure!.map(({ text, chance }) => `“${text.trim()}” ${percent(chance)}`).join(', ')}.</p>
        </div>
      )}
    </>
  );
}

const questions = ['Tell me about the history of bread.', 'How does a volcano work?', 'Write a story about a lighthouse.', 'How does a bicycle stay upright?', 'What should I see in Iceland?', 'Describe how rain forms.', 'Why do cats purr?', 'How is glass made?'];

export function DashboardPage({ api, isReady, back, notice }: { api: Api; isReady: boolean; back: string; notice: ReactNode }) {
  const live = useLive(api);
  const answers = useAnswers();
  const [left, setLeft] = useState(0);
  const [problem, setProblem] = useState<string | null>(null);
  const stop = useRef(new AbortController());
  useEffect(() => {
    stop.current = new AbortController();
    return () => stop.current.abort();
  }, []);
  const askAll = () => {
    setLeft(questions.length);
    setProblem(null);
    for (const content of questions) {
      void api.answer([{ role: 'user', content }], { temperature: 0.2, top_p: 0.9, top_k: 0, max_tokens: 150 }, stop.current.signal, () => {})
        .catch((error: EngineError) => { if (!stop.current.signal.aborted) setProblem(error.message); })
        .finally(() => setLeft((left) => left - 1));
    }
  };
  const metrics = live?.metrics;
  return (
    <Page title="Dashboard" back={back} notice={notice}>
      <p role="status" className="mt-2 text-soft">{live ? `Live from the engine, on ${live.metrics.gpu ? `the graphics chip (${live.metrics.gpu})` : 'the processor'}. The numbers cover the last minute.` : 'No connection to the engine. Trying again every second.'}</p>
      {live && metrics && (
        <>
          <dl className="mt-4 grid grid-cols-2 gap-2.5 @min-[36rem]:grid-cols-3">
            <Tile name="Writing" value={metrics.tokens_per_second?.toFixed(0) ?? '–'}>tokens per second, all answers together</Tile>
            <Tile name="Reading" value={metrics.prompt_tokens_per_second?.toFixed(0) ?? '–'}>tokens per second</Tile>
            <Tile name="Answers" value={metrics.running}>being written, {metrics.waiting} waiting</Tile>
            <Tile name="First word" value={time(metrics.first_token_seconds?.median)}>after the question, slowest 1%: {time(metrics.first_token_seconds?.p99)}</Tile>
            <Tile name="Time per token" value={time(metrics.token_seconds?.median)}>slowest 1%: {time(metrics.token_seconds?.p99)}</Tile>
            <Tile name="Memory blocks" value={metrics.cache_blocks.used}>of {metrics.cache_blocks.total}, {metrics.cache_blocks.kept} kept for later</Tile>
          </dl>
          <Part title="Try it" about="Asks eight questions at once. The engine works on all of them at the same time, and you can watch it below.">
            <LampButton onClick={askAll} disabled={!isReady || left > 0}>{left > 0 ? `${left} answers to go` : 'Ask eight questions'}</LampButton>
            {problem && <p role="alert" className="mt-2">{problem}</p>}
          </Part>
          <Part title="Steps" about="Each bar is one trip through the model. The taller it is, the longer it took."><Timeline steps={live.steps} /></Part>
          <Part title="Memory" about="What the model remembers of each conversation. Every conversation has its own color, and a new answer gives it a new one."><CacheGrid cache={live.cache} /></Part>
        </>
      )}
      <Part title="How sure was it?" about="Pick an answer to see its tokens, and how likely the model thought each of them."><Tokens answers={answers} /></Part>
    </Page>
  );
}
