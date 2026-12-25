import type { ReactNode } from 'react';
import type { Engine } from '../engine/useEngine.ts';
import type { Models } from '../engine/useModels.ts';
import { Page } from '../parts/Page.tsx';
import { ModelList } from './ModelList.tsx';

interface Props {
  models: Models | null;
  engine: Engine;
  onChange: () => void;
  back: string;
  notice: ReactNode;
}

export function ModelsPage({ models, engine, onChange, back, notice }: Props) {
  return (
    <Page title="Models" back={back} notice={notice}>
      <p className="mt-2 text-soft">A model is a large file with everything the AI has learned. Larger ones give better answers, but they are slower and need more memory.</p>
      {models && <ModelList models={models} engine={engine} onChange={onChange} />}
    </Page>
  );
}

// The very first start, instead of an empty chat. As soon as a model is here, the engine loads it by itself.
export function FirstModel({ models, engine, onChange }: Pick<Props, 'models' | 'engine' | 'onChange'>) {
  return (
    <main className="flex min-h-0 flex-1 flex-col overflow-y-auto px-6 mask-b-from-[calc(100%-1.5rem)] [scrollbar-color:var(--color-line)_transparent]">
      <div className="@container m-auto w-full max-w-166 animate-rise pt-2 pb-6 text-center">
        <h1 className="text-[30px]/[1.2] font-bold tracking-[-0.01em] text-balance max-md:text-[25px]">First, Homefire needs a model</h1>
        <p className="mx-auto mt-2 max-w-130 text-soft text-pretty">A model is a file with everything the AI has learned. It is downloaded once, and after that no internet is needed.</p>
        {models && <ModelList models={models} engine={engine} onChange={onChange} />}
      </div>
    </main>
  );
}
