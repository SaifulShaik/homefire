import type { ChatSummary } from '../engine/api.ts';

export interface Excerpt {
  before: string;
  match: string;
  after: string;
}

// The place in a text where a word was found, with a few words around it.
function excerptAt(text: string, start: number, match: string): Excerpt {
  const end = start + match.length;
  let before = text.slice(Math.max(0, start - 16), start);
  let after = text.slice(end, end + 60);
  if (start > before.length) before = `…${before.replace(/^\S*\s/, '')}`;
  if (end + after.length < text.length) after = `${after.replace(/\s\S*$/, '')}…`;
  return { before, match, after };
}

// Finds the chats that have every word somewhere in their title or in what was said. The excerpt shows where, if
// the title doesn't.
export function search(chats: ChatSummary[], texts: Record<string, { text: string }>, query: string): Map<string, Excerpt | null> {
  const words = query.split(/\s+/).filter(Boolean).map((word) => new RegExp(word.replace(/[\\^$.*+?()[\]{}|/]/g, '\\$&'), 'iu'));
  const found = new Map<string, Excerpt | null>();
  for (const { id, title } of chats) {
    const text = texts[id]?.text ?? '';
    const elsewhere = words.filter((word) => !word.test(title)).map((word) => word.exec(text));
    if (elsewhere.includes(null)) continue;
    const first = elsewhere[0];
    found.set(id, first ? excerptAt(text, first.index, first[0]) : null);
  }
  return found;
}
