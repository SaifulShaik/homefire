import { type ReactNode, useId, useState, useSyncExternalStore } from 'react';
import { PlainButton, QuietButton } from '../parts/buttons.tsx';
import { Icon } from '../parts/icons.tsx';
import { Page } from '../parts/Page.tsx';
import type { Choice } from '../parts/theme.ts';
import { settings } from '../store.ts';
import { isWhole, limits, type Settings, usual } from './settings.ts';

interface Props {
  choice: Choice;
  onChoose: (choice: Choice) => void;
  back: string;
  notice: ReactNode;
}

export function SettingsPage({ choice, onChoose, back, notice }: Props) {
  const now = useSyncExternalStore(settings.subscribe, settings.read);
  const change = (changes: Partial<Settings>) => {
    setBefore(null);
    settings.change(changes);
  };
  // What a reset has thrown away. Somebody's own instructions can be a lot of work.
  const [before, setBefore] = useState<{ settings: Settings; choice: Choice } | null>(null);
  const reset = () => {
    setBefore({ settings: now, choice });
    settings.change(usual);
    onChoose('dark');
  };
  const undo = () => {
    settings.change(before!.settings);
    onChoose(before!.choice);
    setBefore(null);
  };
  return (
    <Page title="Settings" back={back} notice={notice}>
      <p className="mt-2 text-soft">Changes are saved right away, and count in every chat from the next answer on.</p>

      <Group name="How it answers">
        <Setting name="Instructions" note="Something the model should keep in mind for every answer, such as “Answer in one short sentence”.">
          {(ids) => <textarea {...ids} rows={3} maxLength={limits.instructions} value={now.instructions} onChange={({ target }) => change({ instructions: target.value })}
            placeholder="Empty: the model's own instructions" className={`block w-full resize-y px-3.5 py-2.5 placeholder:text-soft ${field}`} />}
        </Setting>
        <Setting name="Temperature" note="How adventurous the answers are: at 0 the model always takes the likeliest word, and higher numbers bring more surprises and more mistakes." usual={now.temperature !== usual.temperature && usual.temperature}>
          {(ids) => <Slider {...ids} value={now.temperature} range={limits.temperature} onChange={(temperature) => change({ temperature })} />}
        </Setting>
        <Setting name="Top-p" note="Leaves out unlikely words: at 0.9 the model only picks from the likeliest ones that together make up 90 % of the chances." usual={now.topP !== usual.topP && usual.topP}>
          {(ids) => <Slider {...ids} value={now.topP} range={limits.topP} onChange={(topP) => change({ topP })} />}
        </Setting>
        <Setting name="Top-k" note="Leaves out unlikely words too, but by their number: at 40 the model picks from the 40 likeliest ones, and 0 means no limit." usual={now.topK !== usual.topK && usual.topK}>
          {(ids) => <NumberField {...ids} value={now.topK} range={limits.topK} onChange={(topK) => change({ topK: topK! })} />}
        </Setting>
      </Group>

      <Group name="Length and repetition">
        <Setting name="Longest answer" note="An answer is cut off after this many tokens. 100 tokens are roughly 75 English words." usual={now.longest !== usual.longest && usual.longest}>
          {(ids) => <NumberField {...ids} value={now.longest} range={limits.longest} onChange={(longest) => change({ longest: longest! })} />}
        </Setting>
        <Setting name="Seed" note="With a number here, the same question in a new chat gets the same answer every time. Empty means a new answer each time.">
          {(ids) => <NumberField {...ids} value={now.seed} range={limits.seed} mayBeEmpty onChange={(seed) => change({ seed })} />}
        </Setting>
      </Group>

      <Group name="Look">
        <fieldset className={row}>
          <legend className="contents"><span className="block font-semibold">Day or night</span></legend>
          <p className="text-[14.5px]/[1.5] text-soft @min-[36rem]:col-start-1">Night is the starry sky, day is a printed star map, and the third one goes along with your computer.</p>
          <div className="flex rounded-xl bg-panel p-1 inset-ring-[1.5px] inset-ring-line @min-[36rem]:col-start-2 @min-[36rem]:row-span-2 @min-[36rem]:row-start-1 @min-[36rem]:self-center">
            {([['dark', 'Night', 'moon'], ['light', 'Day', 'sun'], ['system', 'Computer', 'system']] as const).map(([value, name, icon]) => (
              <label key={value} className="relative flex min-h-11 flex-1 cursor-pointer items-center justify-center gap-1.5 rounded-lg px-2 text-[14.5px] font-semibold text-soft hover:text-ink has-checked:bg-lamp has-checked:text-on-lamp has-focus-visible:outline-3 has-focus-visible:outline-offset-2 has-focus-visible:outline-focus">
                <input type="radio" name="look" value={value} checked={choice === value} onChange={() => { setBefore(null); onChoose(value); }} className="sr-only" />
                <Icon name={icon} />{name}
              </label>
            ))}
          </div>
        </fieldset>
      </Group>

      <div className="mt-9 flex flex-wrap items-center gap-x-4 gap-y-2">
        <PlainButton onClick={reset}><Icon name="again" />Reset all settings</PlainButton>
        <p role="status" className="flex items-center gap-1 text-[14.5px] text-soft">
          {before && <>Everything is back to usual. <QuietButton onClick={undo}><span className="font-semibold text-ink underline underline-offset-3">Undo</span></QuietButton></>}
        </p>
      </div>
    </Page>
  );
}

const field = 'rounded-xl bg-panel text-ink outline-[1.5px] outline-line focus:outline-3 focus:outline-focus';
const row = 'grid gap-x-8 gap-y-2 border-t border-line/45 py-5 first-of-type:border-t-0 @min-[36rem]:grid-cols-[1fr_17rem]';

function Group({ name, children }: { name: string; children: ReactNode }) {
  return (
    <section className="mt-9">
      <h2 className="text-[19px] font-bold">{name}</h2>
      {children}
    </section>
  );
}

interface Ids { id: string; 'aria-describedby': string }

// The name and one plain sentence on the left, and the control on the right, or below if there is no room.
// `usual` is there to find the way back, once a value was changed.
function Setting({ name, note, usual = false, children }: { name: string; note: string; usual?: number | false; children: (ids: Ids) => ReactNode }) {
  const id = useId();
  return (
    <div className={row}>
      <div>
        <label htmlFor={id} className="font-semibold">{name}</label>
        <p id={`${id}note`} className="mt-1 text-[14.5px]/[1.5] text-soft">{note}{usual !== false && ` Usually ${usual}.`}</p>
      </div>
      <div className="@min-[36rem]:self-center">{children({ id, 'aria-describedby': `${id}note` })}</div>
    </div>
  );
}

function Slider({ value, range: [least, most], onChange, ...ids }: Ids & { value: number; range: readonly [number, number]; onChange: (value: number) => void }) {
  return (
    <div className="flex items-center gap-4">
      <input type="range" {...ids} min={least} max={most} step={0.05} value={value} onChange={({ target }) => onChange(target.valueAsNumber)}
        className="star-slider min-w-0 flex-1" style={{ '--share': (value - least) / (most - least) } as object} />
      <output htmlFor={ids.id} className="w-10 text-right font-bold tabular-nums">{value.toFixed(2)}</output>
    </div>
  );
}

// Keeps what is being typed, but only passes on numbers that make sense.
function NumberField({ value, range, mayBeEmpty = false, onChange, ...ids }: Ids & { value: number | null; range: readonly [number, number]; mayBeEmpty?: boolean; onChange: (value: number | null) => void }) {
  const [typed, setTyped] = useState<string | null>(null);  // null while nobody types
  const text = typed ?? value?.toString() ?? '';
  const isFine = (text: string) => (text.trim() === '' ? mayBeEmpty : /^\s*\d+\s*$/.test(text) && isWhole(Number(text), range));
  const type = (text: string) => {
    setTyped(text);
    if (isFine(text)) onChange(text.trim() === '' ? null : Number(text));
  };
  const isWrong = !isFine(text);
  return (
    <>
      <input type="text" inputMode="numeric" autoComplete="off" {...ids} aria-invalid={isWrong} value={text} onChange={({ target }) => type(target.value)} onBlur={() => setTyped(null)}
        placeholder={mayBeEmpty ? 'Empty: always new' : undefined} className={`min-h-11 w-full px-3.5 tabular-nums placeholder:text-soft ${field}`} />
      <p role="status" className="mt-1.5 text-[14.5px] empty:hidden">{isWrong && `This has to be a whole number from ${range[0]} to ${range[1].toLocaleString('en')}. Until then, ${value === null ? 'it counts as empty' : `${value} counts`}.`}</p>
    </>
  );
}
