import { memo, useMemo } from 'react';
import { CopyButton } from '../parts/buttons.tsx';
import { Icon } from '../parts/icons.tsx';
import { type Kind, highlight } from './highlight.ts';
import { type Block, type Inline, parseInline, parseMarkdown } from './markdown.ts';

// Where the next word is going to appear.
export function Cursor() {
  return <span aria-hidden="true" className="ml-[0.15em] inline-block h-[1.05em] w-[0.5em] translate-y-[0.16em] rounded-[2px] bg-ember" />;
}

function Inlines({ parts }: { parts: Inline[] }) {
  return parts.map((part, i) => {
    switch (part.type) {
      case 'text': return part.text;
      case 'break': return <br key={i} />;
      case 'code': return <code key={i} className="rounded-[5px] bg-panel px-[5px] py-0.5 font-mono text-[0.9em]">{part.text}</code>;
      case 'strong': return <strong key={i} className="font-bold"><Inlines parts={part.children} /></strong>;
      case 'emphasis': return <em key={i}><Inlines parts={part.children} /></em>;
      case 'deleted': return <del key={i}><Inlines parts={part.children} /></del>;
      case 'link':
        // The title shows where it really leads, because a model can write anything into the text.
        return (
          <a key={i} href={part.address} title={part.address} target="_blank" rel="noopener noreferrer" className="font-semibold underline decoration-2 underline-offset-4 decoration-link hover:decoration-ember">
            <Inlines parts={part.children} />
          </a>
        );
    }
  });
}

function Text({ text, unfinished }: { text: string; unfinished: boolean }) {
  return <><Inlines parts={parseInline(text, unfinished)} />{unfinished && <Cursor />}</>;
}

const colors: Record<Kind, string> = { keyword: 'font-semibold text-keyword', string: 'text-string', number: 'text-number', comment: 'text-comment' };

function Code({ text, language, unfinished }: { text: string; language: string; unfinished: boolean }) {
  const pieces = useMemo(() => highlight(text, language), [text, language]);
  return (
    <figure className="rounded-xl border-[1.5px] border-line/70 bg-panel">
      <figcaption className="flex min-h-9 items-center justify-between border-b-[1.5px] border-line/50 pr-1.5 pl-3.5 text-sm text-soft">
        {language || 'code'}
        {!unfinished && <CopyButton text={text} label="Copy code" />}
      </figcaption>
      <pre tabIndex={0} aria-label="Code" className="overflow-x-auto px-3.5 py-3 font-mono text-[0.9em]/[1.55] [tab-size:4]">
        <code>{pieces.map(({ text, kind }, i) => (kind ? <span key={i} className={colors[kind]}>{text}</span> : text))}</code>
        {unfinished && <Cursor />}
      </pre>
    </figure>
  );
}

const alignments = { left: 'text-left', center: 'text-center', right: 'text-right tabular-nums' };

// Everything inside a part. Only the very last text of an unfinished answer is unfinished itself.
function Blocks({ blocks, unfinished }: { blocks: Block[]; unfinished: boolean }) {
  return blocks.map((block, i) => <BlockView key={i} block={block} unfinished={unfinished && i === blocks.length - 1} />);
}

function BlockView({ block, unfinished }: { block: Block; unfinished: boolean }) {
  switch (block.type) {
    case 'paragraph':
      return <p><Text text={block.text} unfinished={unfinished} /></p>;
    case 'heading': {
      const Heading = `h${Math.min(block.level + 2, 6)}` as 'h3';  // the question above is an h2
      const size = block.level === 1 ? 'text-xl' : block.level === 2 ? 'text-lg' : '';
      return <Heading className={`${size} mt-2 font-bold first:mt-0`}><Text text={block.text} unfinished={unfinished} /></Heading>;
    }
    case 'code':
      return <Code text={block.text} language={block.language} unfinished={unfinished} />;
    case 'quote':
      return <blockquote className="flex flex-col gap-3 border-y-[1.5px] border-line py-3 pl-6 italic"><Blocks blocks={block.blocks} unfinished={unfinished} /></blockquote>;
    case 'rule':
      return <hr className="border-t-[1.5px] border-line" />;
    case 'table':
      return (
        <div tabIndex={0} role="region" aria-label="Table" className="overflow-x-auto rounded-xl border-[1.5px] border-line/70 bg-panel">
          <table className="w-full border-collapse">
            <thead className="border-b-[1.5px] border-line">
              <tr>{block.head.map((text, i) => <th key={i} className={`px-3.5 py-2 font-bold ${alignments[block.alignments[i] ?? 'left']}`}><Text text={text} unfinished={false} /></th>)}</tr>
            </thead>
            <tbody>
              {block.rows.map((row, y) => (
                <tr key={y} className="border-line/50 not-first:border-t">
                  {row.map((text, x) => <td key={x} className={`px-3.5 py-2 align-top ${alignments[block.alignments[x] ?? 'left']}`}><Text text={text} unfinished={false} /></td>)}
                </tr>
              ))}
            </tbody>
          </table>
        </div>
      );
    case 'list': {
      const items = block.items.map(({ done, blocks }, i) => {
        const last = unfinished && i === block.items.length - 1;
        return (
          <li key={i} className={done === null ? 'pl-1' : 'relative list-none pl-1'}>
            {done !== null && <span role="img" aria-label={done ? 'Done:' : 'Open:'} className="absolute top-[5px] -left-5 size-4 rounded-[4px] border-[1.5px] border-current [&>svg]:size-full">{done && <Icon name="done" />}</span>}
            <div className="flex flex-col gap-2">
              {blocks.length > 0 ? <Blocks blocks={blocks} unfinished={last} /> : last && <span><Cursor /></span>}
            </div>
          </li>
        );
      });
      const style = 'flex flex-col gap-2 pl-6';
      return block.start === null ? <ul className={`${style} list-disc`}>{items}</ul> : <ol start={block.start} className={`${style} list-decimal`}>{items}</ol>;
    }
  }
}

// A part is only drawn again if its text has changed. Otherwise a long answer would slow down with every word.
const Part = memo(
  ({ block, unfinished }: { source: string; block: Block; unfinished: boolean }) => <BlockView block={block} unfinished={unfinished} />,
  (before, after) => before.source === after.source && before.unfinished === after.unfinished,
);

export function Markdown({ text, unfinished = false }: { text: string; unfinished?: boolean }) {
  const parts = useMemo(() => parseMarkdown(text), [text]);
  return (
    <div className="flex flex-col gap-3 wrap-anywhere">
      {parts.map(({ source, block }, i) => <Part key={i} source={source} block={block} unfinished={unfinished && i === parts.length - 1} />)}
      {unfinished && parts.length === 0 && <p><Cursor /></p>}
    </div>
  );
}
