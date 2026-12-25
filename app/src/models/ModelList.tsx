import { type ReactNode, useState } from 'react';
import type { Model } from '../engine/api.ts';
import { type Engine, shortName } from '../engine/useEngine.ts';
import type { Models } from '../engine/useModels.ts';
import { PlainButton } from '../parts/buttons.tsx';
import { ConfirmDialog } from '../parts/ConfirmDialog.tsx';
import { Icon } from '../parts/icons.tsx';
import { Notice } from '../parts/Notice.tsx';
import { api } from '../store.ts';
import { fileSize, memorySize, stateOf, timeLeft, useOf } from './about.ts';
import { ModelStar } from './ModelStar.tsx';

interface Props {
  models: Models;
  engine: Engine;
  onChange: () => void;  // something is different now, so look again
}

// All models next to each other, or below each other if there is no room, on one line like a constellation.
export function ModelList({ models: { list, memory, speed }, engine, onChange }: Props) {
  const [problem, setProblem] = useState<string | null>(null);
  const [deleting, setDeleting] = useState<Model | null>(null);
  const act = async (action: Promise<unknown>) => {
    setProblem(null);
    await action.catch((error: Error) => setProblem(error.message));
    onChange();
  };
  const suggested = list.some(({ status }) => status === 'installed') ? null : list.findLast(({ fits }) => fits);
  const running = list.find(({ status }) => status === 'downloading');
  return (
    <>
      <ol className="mt-7 grid gap-x-4 gap-y-7 text-left @min-[36rem]:grid-cols-3">
        {list.map((model) => {
          const state = stateOf(model, engine), { name } = model;
          const isElsewhere = running !== undefined && running !== model;
          return (
            <li key={name} id={name} aria-label={shortName(name)} tabIndex={-1} className="group relative flex gap-x-4 rounded-xl [--focus-offset:6px] @min-[36rem]:flex-col @min-[36rem]:items-center @min-[36rem]:text-center">
              {/* The line to the next star. */}
              <span aria-hidden="true" className="absolute border-line/70 group-last:hidden top-19 -bottom-6 left-9 border-l-[1.3px] @min-[36rem]:top-13 @min-[36rem]:bottom-auto @min-[36rem]:left-[calc(50%+3.4rem)] @min-[36rem]:right-[calc(-50%+2.4rem)] @min-[36rem]:border-l-0 @min-[36rem]:border-t-[1.3px]" />
              <ModelStar model={model} state={state} />
              <div className="flex min-w-0 flex-1 flex-col @min-[36rem]:mt-2 @min-[36rem]:items-center">
                <h2 className="text-lg font-bold">{shortName(name)}</h2>
                <p className="mt-0.5 text-[14.5px]/[1.45] text-soft">{useOf(model)}</p>
                <p className="mt-2 mb-3 text-[14.5px]/[1.5] text-soft">
                  {state === 'downloading' ? <Progress model={model} speed={speed} /> : (
                    <>
                      {state === 'started' ? <Fact value={fileSize(model.downloaded_bytes)}>of {fileSize(model.download_bytes)} are here</Fact>
                        : <Fact value={fileSize(model.download_bytes)}>{state === 'missing' ? 'to download' : 'on the disk'}</Fact>}
                      <Fact value={memorySize(model.memory_bytes)}>of memory needed</Fact>
                      <span className="block">{model.fits ? 'Fits this computer' : <b className="font-semibold text-ink">Too large for this computer</b>}</span>
                    </>
                  )}
                </p>
                {model.message && state !== 'downloading' && <p role="alert" className="mb-3 text-[14.5px]/[1.45] font-semibold wrap-anywhere">{model.message}</p>}
                <div className="mt-auto flex min-h-11 items-center gap-1.5">
                  {state === 'in use' && <p className="flex items-center gap-1.5 font-semibold"><Icon name="done" />In use</p>}
                  {state === 'loading' && <p className="font-semibold">Loading</p>}
                  {/* The same button for all of this, so that the keyboard stays where it is when the words change. */}
                  {(state === 'downloading' || (model.fits && state !== 'in use' && state !== 'loading')) && (
                    <PlainButton label={state === 'installed' ? `Use ${shortName(name)}` : `${verbs[state]} ${shortName(name)}`} isMain={model === suggested && state !== 'downloading'} disabled={isElsewhere && state !== 'installed'} onClick={({ currentTarget }) => {
                      if (state === 'installed') (currentTarget.closest('li') as HTMLElement).focus();
                      void act(state === 'downloading' ? api.pauseDownload() : state === 'installed' ? api.loadModel(name) : api.downloadModel(name));
                    }}>
                      {state === 'downloading' ? <Icon name="pause" /> : state !== 'installed' && <Icon name="download" />}{verbs[state]}
                    </PlainButton>
                  )}
                  {state !== 'missing' && state !== 'downloading' && (
                    <button type="button" aria-label={`Delete ${shortName(name)}`} title="Delete" onClick={() => setDeleting(model)} className="grid size-11 place-items-center rounded-full text-soft hover:bg-panel hover:text-ink"><Icon name="delete" /></button>
                  )}
                </div>
              </div>
            </li>
          );
        })}
      </ol>
      {problem && <div className="mt-6 text-left"><Notice>{problem}</Notice></div>}
      <p className="mt-7 text-[14.5px] text-soft">
        {running ? 'You can close this page or chat with another model in the meantime. The download goes on as long as the engine runs, and a pause keeps what is here.'
          : `This computer has ${memorySize(memory)} of memory. A model may use up to three quarters of it, so that there is enough left for everything else.`}
      </p>
      {deleting && (
        <ConfirmDialog title="Delete this model?" action="Delete model" onClose={() => setDeleting(null)}
          text={`${shortName(deleting.name)} takes up ${fileSize(deleting.downloaded_bytes)} on this computer. Your chats stay, and you can download it again later.`}
          onConfirm={() => api.deleteModel(deleting.name)}
          onDone={() => {
            setProblem(null);
            onChange();
            document.getElementById(deleting.name)?.focus();
          }} />
      )}
    </>
  );
}

const verbs = { missing: 'Download', started: 'Continue', downloading: 'Pause', installed: 'Use', loading: '', 'in use': '' };

function Fact({ value, children }: { value: string; children: ReactNode }) {
  return <span className="block"><b className="font-bold text-ink tabular-nums">{value}</b> {children}</span>;
}

// Three lines, like the facts that were there before, so that nothing below jumps.
function Progress({ model: { name, download_bytes: all, downloaded_bytes: here }, speed }: { model: Model; speed: number | null }) {
  const percent = Math.floor((here / all) * 100);
  return (
    <>
      <span role="progressbar" aria-label={`Downloading ${shortName(name)}`} aria-valuenow={percent} className="block"><b className="text-ink tabular-nums">{percent} %</b> of {fileSize(all)}</span>
      <span className="block tabular-nums">{speed ? `${fileSize(speed)} per second` : 'Connecting'}</span>
      <span className="block tabular-nums">{speed ? timeLeft(all - here, speed) : '\u00a0'}</span>
    </>
  );
}
