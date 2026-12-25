// Reads the Markdown that models write. What comes out is plain data and never HTML, so nothing a model writes
// can become code in this page. This covers what models use. Everything else stays the text it is.

export type Inline =
  | { type: 'text'; text: string }
  | { type: 'break' }
  | { type: 'code'; text: string }
  | { type: 'link'; address: string; children: Inline[] }
  | { type: 'strong' | 'emphasis' | 'deleted'; children: Inline[] };

export type Alignment = 'left' | 'center' | 'right' | undefined;
export interface ListItem {
  done: boolean | null;  // for a list of tasks
  blocks: Block[];
}
// The texts in here still have to go through parseInline.
export type Block =
  | { type: 'paragraph'; text: string }
  | { type: 'heading'; level: number; text: string }
  | { type: 'code'; language: string; text: string }
  | { type: 'quote'; blocks: Block[] }
  | { type: 'list'; start: number | null; items: ListItem[] }  // `start` is the first number, if it has numbers
  | { type: 'table'; alignments: Alignment[]; head: string[]; rows: string[][] }
  | { type: 'rule' };

const deepest = 8;  // lists and quotes inside each other. Further in, they stay text

const patterns = {
  fence: /^[ \t]*(`{3,}|~{3,})([^`]*)$/,
  heading: /^ {0,3}(#{1,6})(?:[ \t]+(.*))?$/,
  rule: /^ {0,3}([-*_])(?:[ \t]*\1){2,}[ \t]*$/,
  quote: /^ {0,3}> ?/,
  item: /^([ \t]*)([-*+]|\d{1,9}[.)])(?:[ \t]+(.*))?$/,
  tableLine: /^[ \t]*\|?[ \t]*:?-+:?[ \t]*(?:\|[ \t]*:?-+:?[ \t]*)*\|?[ \t]*$/,
};

const isEmpty = (line: string) => line.trim() === '';
const isNumber = (marker: string) => /\d/.test(marker);

// How far a line is indented. A tab counts as four spaces.
function indentOf(line: string): number {
  let columns = 0;
  for (const letter of line) {
    if (letter === ' ') columns += 1;
    else if (letter === '\t') columns += 4;
    else break;
  }
  return columns;
}

function unindent(line: string, columns: number): string {
  let removed = 0, i = 0;
  while (removed < columns && (line[i] === ' ' || line[i] === '\t')) removed += line[i++] === '\t' ? 4 : 1;
  return line.slice(i);
}

function nextText(lines: string[], from: number): number {
  while (from < lines.length && isEmpty(lines[from]!)) ++from;
  return from;
}

function splitRow(line: string): string[] {
  const row = line.trim(), cells: string[] = [];
  let cell = '';
  for (let i = row.startsWith('|') ? 1 : 0; i < row.length; ++i) {
    if (row[i] === '|') {
      cells.push(cell.trim());
      cell = '';
    } else {
      if (row[i] === '\\' && row[i + 1] === '|') ++i;
      cell += row[i];
    }
  }
  if (cell || cells.length === 0) cells.push(cell.trim());
  return cells;
}

function startsTable(lines: string[], i: number): boolean {
  const next = lines[i + 1];
  return lines[i]!.includes('|') && next !== undefined && patterns.tableLine.test(next) &&
    splitRow(lines[i]!).length === splitRow(next).length;
}

// Whether a line ends the paragraph before it. A number only does if it is 1, because a sentence can also
// continue with something like "2024." at the start of a line.
function startsBlock(lines: string[], i: number): boolean {
  const line = lines[i]!, item = line.match(patterns.item);
  return (item !== null && item[3] !== undefined && (!isNumber(item[2]!) || parseInt(item[2]!) === 1)) ||
    patterns.fence.test(line) || patterns.heading.test(line) || patterns.rule.test(line) || patterns.quote.test(line) ||
    startsTable(lines, i);
}

// Reads the block that starts at a line. `end` is the first line after it.
function readBlock(lines: string[], start: number, depth: number): { block: Block; end: number } {
  const line = lines[start]!;
  let end = start + 1;

  const fence = line.match(patterns.fence);
  if (fence) {
    const closing = new RegExp(`^[ \\t]*${fence[1]![0]}{${fence[1]!.length},}[ \\t]*$`);
    const text = [];
    while (end < lines.length && !closing.test(lines[end]!)) text.push(unindent(lines[end++]!, indentOf(line)));
    const language = fence[2]!.trim().split(/\s/)[0]!.toLowerCase();
    return { block: { type: 'code', language, text: text.join('\n') }, end: end + 1 };
  }
  const heading = line.match(patterns.heading);
  if (heading) {
    const text = (heading[2] ?? '').trimEnd();
    let last = text.length;  // without the signs that some put at the end too
    while (text[last - 1] === '#') --last;
    return { block: { type: 'heading', level: heading[1]!.length, text: (last === 0 || text[last - 1] === ' ' ? text.slice(0, last) : text).trim() }, end };
  }
  if (patterns.rule.test(line)) return { block: { type: 'rule' }, end };
  if (patterns.quote.test(line) && depth < deepest) {
    while (end < lines.length && patterns.quote.test(lines[end]!)) ++end;
    const inside = lines.slice(start, end).map((quoted) => quoted.replace(patterns.quote, ''));
    return { block: { type: 'quote', blocks: readBlocks(inside, depth + 1) }, end };
  }
  if (patterns.item.test(line) && depth < deepest) return readList(lines, start, depth);
  if (startsTable(lines, start)) {
    const head = splitRow(line);
    const alignments = splitRow(lines[start + 1]!).map((cell): Alignment =>
      cell.endsWith(':') ? (cell.startsWith(':') ? 'center' : 'right') : cell.startsWith(':') ? 'left' : undefined);
    const rows = [];
    for (end = start + 2; end < lines.length && lines[end]!.includes('|'); ++end) {
      const cells = splitRow(lines[end]!);
      rows.push(head.map((_, column) => cells[column] ?? ''));
    }
    return { block: { type: 'table', alignments, head, rows }, end };
  }
  while (end < lines.length && !isEmpty(lines[end]!) && !startsBlock(lines, end)) ++end;
  return { block: { type: 'paragraph', text: lines.slice(start, end).map((part) => part.trim()).join('\n') }, end };
}

function readList(lines: string[], start: number, depth: number): { block: Block; end: number } {
  const [, space, marker] = lines[start]!.match(patterns.item)!;
  const indent = indentOf(space!);
  const items: ListItem[] = [];
  let i = start;
  while (true) {
    const [, , ownMarker, text] = lines[i++]!.match(patterns.item)!;
    const task = text?.match(/^\[([ xX])\][ \t]+(.*)$/);
    const own = [task ? task[2]! : text ?? ''];
    while (i < lines.length) {
      const next = nextText(lines, i);
      // Models often indent the second level by only two spaces, also where the rules ask for three.
      const belongs = next < lines.length && indentOf(lines[next]!) >= indent + 2;
      if (belongs) {
        for (; i < next; ++i) own.push('');
        own.push(unindent(lines[i++]!, indent + ownMarker!.length + 1));
      } else if (next === i && !startsBlock(lines, i) && !patterns.item.test(lines[i]!)) {
        own.push(lines[i++]!);  // the rest of a paragraph, which doesn't have to be indented
      } else break;
    }
    items.push({ done: task ? task[1] !== ' ' : null, blocks: readBlocks(own, depth + 1) });

    const next = nextText(lines, i);
    const following = lines[next]?.match(patterns.item);
    const continues = following && isNumber(following[2]!) === isNumber(marker!) && !patterns.rule.test(lines[next]!) &&
      Math.abs(indentOf(following[1]!) - indent) < 2;
    if (!continues) return { block: { type: 'list', start: isNumber(marker!) ? parseInt(marker!) : null, items }, end: i };
    i = next;
  }
}

function readBlocks(lines: string[], depth: number): Block[] {
  const blocks = [];
  for (let i = nextText(lines, 0); i < lines.length; i = nextText(lines, i)) {
    const { block, end } = readBlock(lines, i, depth);
    blocks.push(block);
    i = end;
  }
  return blocks;
}

// The parts of a text from top to bottom, each with the lines it was made from. As long as those stay the same,
// the part doesn't have to be drawn again.
export function parseMarkdown(text: string): { source: string; block: Block }[] {
  const lines = text.replace(/\r\n?/g, '\n').split('\n');
  const parts = [];
  for (let i = nextText(lines, 0); i < lines.length; i = nextText(lines, i)) {
    const { block, end } = readBlock(lines, i, 0);
    parts.push({ source: lines.slice(i, end).join('\n'), block });
    i = end;
  }
  return parts;
}

// An address that is safe to open, or null. Others, such as javascript:, could run code in this page.
export function safeAddress(address: string): string | null {
  return /^(https?:\/\/|mailto:)/i.test(address) && URL.canParse(address) ? new URL(address).href : null;
}

type Mark = '*' | '_' | '~';
interface Marks {
  type: 'marks';
  mark: Mark;
  count: number;
  opens: boolean;
  closes: boolean;
}

const isMark = (letter: string): letter is Mark => letter === '*' || letter === '_' || letter === '~';
const isSpace = (letter: string) => letter === '' || /\s/.test(letter);
const isSign = (letter: string) => /[\p{P}\p{S}]/u.test(letter);
const mostOpenMarks = 40;

function runLength(text: string, start: number): number {
  let end = start;
  while (text[end] === text[start]) ++end;
  return end - start;
}

// Whether marks such as ** can begin or end something. This is CommonMark's rule, and it keeps "2 * 3 * 4" and
// "some_file_name" as they are.
function readMarks(text: string, start: number, count: number): Marks {
  const mark = text[start] as Mark, before = text[start - 1] ?? '', after = text[start + count] ?? '';
  const left = !isSpace(after) && (!isSign(after) || isSpace(before) || isSign(before));
  const right = !isSpace(before) && (!isSign(before) || isSpace(after) || isSign(after));
  const inWord = mark === '_' && left && right;
  return { type: 'marks', mark, count, opens: left && (!inWord || isSign(before)), closes: right && (!inWord || isSign(after)) };
}

// Finds [text](address) and returns where it ends. Both parts have a limit, because a long text full of open
// brackets would otherwise be searched to its end again for every single one.
function readLink(text: string, start: number): { label: string; address: string; end: number } | null {
  const findEnd = (from: number, open: string, close: string, most: number) => {
    let depth = 1;
    for (let i = from; i < Math.min(text.length, from + most); ++i) {
      if (text[i] === '\\') ++i;
      else if (text[i] === open) ++depth;
      else if (text[i] === close && --depth === 0) return i;
    }
    return -1;
  };
  const labelEnd = findEnd(start + 1, '[', ']', 500);
  if (labelEnd < 0 || text[labelEnd + 1] !== '(') return null;
  const end = findEnd(labelEnd + 2, '(', ')', 2000);
  if (end < 0) return null;
  const address = text.slice(labelEnd + 2, end).trim().split(/\s/)[0]!.replace(/^<|>$/g, '');
  return { label: text.slice(start + 1, labelEnd), address, end: end + 1 };
}

// An address in the middle of a sentence, without the comma or bracket after it.
function readAddress(text: string, start: number): string | null {
  const found = /https?:\/\/[^\s<>"`|]+/iy;
  found.lastIndex = start;
  let address = found.exec(text)?.[0];
  if (!address) return null;
  const count = (letter: string) => address!.split(letter).length;
  while (/[.,;:!?'*_~]$/.test(address) || (address.endsWith(')') && count(')') > count('('))) address = address.slice(0, -1);
  return safeAddress(address) && address;
}

// Reads what is inside a line: bold, code, links and so on. `unfinished` means that more text is on its way. Then
// something that has begun but not ended yet counts as complete, or its marks would flash up while it is written.
export function parseInline(text: string, unfinished = false, insideLink = false): Inline[] {
  let length = text.length;
  while (unfinished && length > 0 && (isMark(text[length - 1]!) || text[length - 1] === '`')) --length;
  text = text.slice(0, length);

  const parts: (Inline | Marks)[] = [];
  const unmatched = new Set<number>();  // numbers of backticks that don't come again
  let plain = '';
  const add = (...more: (Inline | Marks)[]) => {
    if (plain) parts.push({ type: 'text', text: plain });
    plain = '';
    parts.push(...more);
  };
  for (let i = 0; i < length; ) {
    const letter = text[i]!, next = text[i + 1] ?? '';
    if (letter === '\\' && /[!-/:-@[-`{-~]/.test(next)) {
      plain += next;
      i += 2;
    } else if (letter === '\n') {
      add({ type: 'break' });
      ++i;
    } else if (letter === '`') {
      const count = runLength(text, i), start = i + count;
      let end = unmatched.has(count) ? length : start;
      while (end < length && !(text[end] === '`' && runLength(text, end) === count)) end += text[end] === '`' ? runLength(text, end) : 1;
      if (end < length || (unfinished && !unmatched.has(count))) {
        add({ type: 'code', text: text.slice(start, end).replace(/^ (.*[^ ].*) $/s, '$1') });
        i = end + count;
      } else {
        unmatched.add(count);
        plain += text.slice(i, start);
        i = start;
      }
    } else if (letter === '[' || (letter === '!' && next === '[')) {
      const link = insideLink ? null : readLink(text, letter === '!' ? i + 1 : i);
      if (link) {
        // A picture becomes a link too. Loading it would tell its website that somebody is reading this.
        const address = safeAddress(link.address), children = parseInline(link.label || link.address, false, true);
        add(...(address ? [{ type: 'link' as const, address, children }] : children));
        i = link.end;
      } else {
        plain += letter;
        ++i;
      }
    } else if (/[hH]/.test(letter) && !insideLink && !/[\p{L}\p{N}]$/u.test(plain) && readAddress(text, i)) {
      const address = readAddress(text, i)!;
      add({ type: 'link', address: safeAddress(address)!, children: [{ type: 'text', text: address }] });
      i += address.length;
    } else if (isMark(letter)) {
      const count = runLength(text, i);
      const marks = count <= 3 && (letter !== '~' || count === 2) ? readMarks(text, i, count) : null;
      if (marks?.opens || marks?.closes) add(marks);
      else plain += text.slice(i, i + count);
      i += count;
    } else {
      plain += letter;
      ++i;
    }
  }
  add();
  return pairMarks(parts, unfinished);
}

// Turns pairs of marks and what is between them into bold, italic and crossed-out text.
function pairMarks(parts: (Inline | Marks)[], unfinished: boolean): Inline[] {
  const result: (Inline | Marks)[] = [];
  const open = { '*': 0, _: 0, '~': 0 };
  const asText = (part: Inline | Marks): Inline => {
    if (part.type !== 'marks') return part;
    --open[part.mark];
    return { type: 'text', text: part.mark.repeat(part.count) };
  };
  const close = (start: number, count: number) => {
    const marks = result[start] as Marks;
    const children = result.splice(start + 1).map(asText);
    if (marks.count === count) {
      result.pop();
      --open[marks.mark];
    } else {
      result[start] = { ...marks, count: marks.count - count };
    }
    result.push({ type: marks.mark === '~' ? 'deleted' : count === 2 ? 'strong' : 'emphasis', children });
  };
  for (const part of parts) {
    if (part.type !== 'marks') {
      result.push(part);
      continue;
    }
    let { count } = part;
    while (part.closes && count > 0 && open[part.mark] > 0) {
      const start = result.findLastIndex((other) => other.type === 'marks' && other.mark === part.mark);
      const width = Math.min(count, (result[start] as Marks).count, 2);
      close(start, width);
      count -= width;
    }
    if (count === 0) continue;
    const allOpen = open['*'] + open._ + open['~'];
    if (part.opens && allOpen < mostOpenMarks) {
      ++open[part.mark];
      result.push({ ...part, count });
    } else {
      result.push({ type: 'text', text: part.mark.repeat(count) });
    }
  }
  for (let start = result.length - 2; unfinished && start >= 0; --start) {
    const part = result[start]!;
    if (part.type === 'marks' && part.count >= 2) close(start, 2);
  }
  return result.map(asText);
}
