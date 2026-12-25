import assert from 'node:assert/strict';
import { readFileSync, readdirSync } from 'node:fs';
import { test } from 'node:test';
import { highlight } from '../src/chat/highlight.ts';
import { parseInline, parseMarkdown, safeAddress } from '../src/chat/markdown.ts';

// Short forms, so that the expected results fit on a line.
const short = (parts) => parts.map((part) => {
  if (part.type === 'text') return part.text;
  if (part.type === 'break') return '⏎';
  if (part.type === 'code') return `<c ${part.text}>`;
  if (part.type === 'link') return `<a ${part.address} ${short(part.children)}>`;
  return `<${{ strong: 'b', emphasis: 'i', deleted: 'd' }[part.type]} ${short(part.children)}>`;
}).join('');
const inline = (text, unfinished) => short(parseInline(text, unfinished));
const blocks = (text) => parseMarkdown(text).map(({ block }) => block);
const outline = (list) => list.map((block) => {
  switch (block.type) {
    case 'paragraph': return `p(${block.text})`;
    case 'heading': return `h${block.level}(${block.text})`;
    case 'code': return `code:${block.language}(${block.text})`;
    case 'quote': return `quote(${outline(block.blocks)})`;
    case 'list': return `${block.start ?? 'ul'}[${block.items.map((item) => (item.done === null ? '' : item.done ? 'x ' : '_ ') + outline(item.blocks)).join(', ')}]`;
    case 'table': return `table(${block.head.join('|')} ${block.alignments.map((a) => a?.[0] ?? '-').join('')} ${block.rows.map((row) => row.join('|')).join(' ')})`;
    default: return block.type;
  }
}).join(' ');
const page = (text) => outline(blocks(text));

test('reads marks inside a line', () => {
  const cases = {
    'plain text': 'plain text',
    'a **bold** word': 'a <b bold> word',
    '*it* and _it_': '<i it> and <i it>',
    '***both***': '<i <b both>>',
    '**bold with *italic* inside**': '<b bold with <i italic> inside>',
    '~~gone~~ but ~this~ stays': '<d gone> but ~this~ stays',
    '2 * 3 * 4 and a*b': '2 * 3 * 4 and a*b',
    'some_file_name and __init__': 'some_file_name and <b init>',
    '**never closed': '**never closed',
    'closed** only': 'closed** only',
    '****': '****',
    '\\*not italic\\*': '*not italic*',
    'one\ntwo': 'one⏎two',
    '`code` and `` a ` b ``': '<c code> and <c a ` b>',
    '`**not bold**`': '<c **not bold**>',
    'a ` alone': 'a ` alone',
    '**`x`**: text': '<b <c x>>: text',
    '🔥**hot**🔥': '🔥<b hot>🔥',
  };
  for (const [text, expected] of Object.entries(cases)) assert.equal(inline(text), expected, text);
});

test('reads links, and only opens websites and emails', () => {
  const cases = {
    '[Example](https://example.com/a)': '<a https://example.com/a Example>',
    '[**bold** link](https://example.com)': '<a https://example.com/ <b bold> link>',
    '[with title](https://example.com "Title")': '<a https://example.com/ with title>',
    '[brackets](https://example.com/a_(b))': '<a https://example.com/a_(b) brackets>',
    '[mail](mailto:a@example.com)': '<a mailto:a@example.com mail>',
    'See https://example.com/a_b, or not.': 'See <a https://example.com/a_b https://example.com/a_b>, or not.',
    '(https://example.com)': '(<a https://example.com/ https://example.com>)',
    '**https://example.com**': '<b <a https://example.com/ https://example.com>>',
    '![a cat](https://example.com/cat.png)': '<a https://example.com/cat.png a cat>',
    '[run](javascript:alert(1))': 'run',
    '[run](JaVaScRiPt:alert(1))': 'run',
    '[run]( javascript:alert(1))': 'run',
    '[run](data:text/html,<script>alert(1)</script>)': 'run',
    '[run](vbscript:x)': 'run',
    '[file](file:///etc/passwd)': 'file',
    '[here](/api/chats)': 'here',
    '[broken](https://)': 'broken',
    '[no address] and [x](never closed': '[no address] and [x](never closed',
  };
  for (const [text, expected] of Object.entries(cases)) assert.equal(inline(text), expected, text);
  for (const address of ['java\nscript:alert(1)', '\u0001javascript:alert(1)', '//example.com', 'blob:https://example.com/x', '']) {
    assert.equal(safeAddress(address), null, address);
  }
});

test('leaves HTML as the text it is', () => {
  const attack = '<img src=x onerror=alert(1)> <script>alert(1)</script> &lt;b&gt;';
  assert.deepEqual(parseInline(attack), [{ type: 'text', text: attack }]);
  assert.equal(page('<div onclick="x()">\n\n</div>'), 'p(<div onclick="x()">) p(</div>)');
});

test('reads blocks', () => {
  assert.equal(page('# One\n\nText\nmore\n\n## Two ##\n### C#\n---\nEnd'), 'h1(One) p(Text\nmore) h2(Two) h3(C#) rule p(End)');
  assert.equal(page('> quoted\n> > twice\n\nafter'), 'quote(p(quoted) quote(p(twice))) p(after)');
  assert.equal(page('```python\nx = 1\n\n  y\n```\nafter'), 'code:python(x = 1\n\n  y) p(after)');
  assert.equal(page('~~~\n```\n~~~'), 'code:(```)');
  assert.equal(page('```js\nnot closed yet'), 'code:js(not closed yet)');
  assert.equal(page('#hashtag and 1.5 kg'), 'p(#hashtag and 1.5 kg)');
  assert.equal(page('It was in\n2024. A good year.'), 'p(It was in\n2024. A good year.)');
  assert.equal(page('* * *'), 'rule');
  assert.equal(page('\r\nwindows\r\n\r\nlines\r\n'), 'p(windows) p(lines)');
  assert.equal(page(''), '');
  assert.equal(page('  \n \n'), '');
});

test('reads lists', () => {
  assert.equal(page('Three tips:\n1. one\n2. two\n\n3. three'), 'p(Three tips:) 1[p(one), p(two), p(three)]');
  assert.equal(page('- a\n- b\n  more\nand more\n\nafter'), 'ul[p(a), p(b\nmore\nand more)] p(after)');
  assert.equal(page('- a\n  - a1\n    - a11\n  - a2\n- b'), 'ul[p(a) ul[p(a1) ul[p(a11)], p(a2)], p(b)]');
  assert.equal(page('1. a\n  - only two spaces\n2. b'), '1[p(a) ul[p(only two spaces)], p(b)]');
  assert.equal(page('1. a\n\n   second paragraph\n\n   ```sh\n   ls\n\n   pwd\n   ```\n2. b'), '1[p(a) p(second paragraph) code:sh(ls\n\npwd), p(b)]');
  assert.equal(page('1. a\n```\ncode\n```\n2. b'), '1[p(a)] code:(code) 2[p(b)]');
  assert.equal(page('- [ ] open\n- [x] done\n- [link](x)'), 'ul[_ p(open), x p(done), p([link](x))]');
  assert.equal(page('- a\n1. b'), 'ul[p(a)] 1[p(b)]');
  assert.equal(page('-\n- b'), 'ul[, p(b)]');
  assert.equal(page('\t- tab\n\t\t- deeper'), 'ul[p(tab) ul[p(deeper)]]');
});

test('reads tables', () => {
  assert.equal(page('| a | b | c |\n|:--|:-:|--:|\n| 1 | 2 | 3 |\n| 4 |\n\nafter'), 'table(a|b|c lcr 1|2|3 4||) p(after)');
  assert.equal(page('Text:\na | b\n--|--\n1 \\| 2 | `x`'), 'p(Text:) table(a|b -- 1 | 2|`x`)');
  assert.equal(page('| a | b |\n|---|'), 'p(| a | b |\n|---|)');
  assert.equal(page('this | that\nis no table'), 'p(this | that\nis no table)');
});

test('shows no marks while something is still being written', () => {
  const cases = {
    '1. **Take a': '1. <b Take a>',
    'a **': 'a ',
    '**bold*': '<b bold>',
    '**bold** and `co': '<b bold> and <c co>',
    '**bold with `code': '<b bold with <c code>>',
    '~~go': '<d go>',
    '2 * 3': '2 * 3',
  };
  for (const [text, expected] of Object.entries(cases)) assert.equal(inline(text, true), expected, text);
  // Every beginning of a text can be read, and nothing in it gets lost.
  const text = 'Here is **bold with `code` and *more***:\n\n1. a [link](https://example.com)\n   - b\n\n| x | y |\n|---|---|\n| 1 | ~~2~~ |\n\n```js\nx()\n```';
  for (let end = 0; end <= text.length; ++end) {
    for (const { block } of parseMarkdown(text.slice(0, end))) if ('text' in block) parseInline(block.text, true);
  }
});

test('knows which parts have changed', () => {
  const text = '# Title\n\nFirst\n\n- a\n- b\n\nLast', more = `${text} words`;
  const before = parseMarkdown(text).map(({ source }) => source), after = parseMarkdown(more).map(({ source }) => source);
  assert.deepEqual(before, ['# Title', 'First', '- a\n- b', 'Last']);
  assert.deepEqual(after.slice(0, -1), before.slice(0, -1));
  assert.equal(after.at(-1), 'Last words');
});

// The answers of a small model sometimes repeat one sign forever. That must not stop the page.
test('stays fast with strange texts', () => {
  const signs = ['*', '**a', 'a**', '*a ', '_a', '`', '`a ', '```', '[', '![', '[a](', '](', '(', '<', '>', '> ', '- ', '-', '1. ', '1.\n', '#', '# ', '|', '|-', '|a|\n|-|\n', '\\', '~~', '~~a ',
    ' ', '\n', '\n- ', '\n  - ', 'http://', 'https://a.b/', '&', '"', '\t', '- [ ] ', '* * ', '--- ', '**[`', '\n\n1. a\n\n'];
  const started = performance.now();
  for (const sign of signs) {
    const text = sign.repeat(Math.ceil(30_000 / sign.length)), begin = performance.now();
    const deepest = (part) => 1 + Math.max(0, ...(part.children ?? part.blocks ?? part.items ?? []).map(deepest));
    for (const { block } of parseMarkdown(text)) {
      assert.ok(deepest(block) < 50, sign);
      for (const unfinished of [false, true]) if (block.text !== undefined) for (const part of parseInline(block.text, unfinished)) assert.ok(deepest(part) < 100, sign);
    }
    for (const language of ['python', 'js', 'c', 'bash', 'html']) highlight(text, language);
    assert.ok(performance.now() - begin < 1000, `${JSON.stringify(sign)} took ${Math.round(performance.now() - begin)} ms`);
  }
  assert.ok(performance.now() - started < 10_000);
});

test('colors code without changing it', () => {
  const colors = (code, language) => highlight(code, language).filter(({ kind }) => kind).map(({ text, kind }) => `${kind[0]}:${text}`).join(' ');
  assert.equal(colors('def f(x1):  # note\n    return "a # b" + 9/5', 'python'), 'k:def c:# note k:return s:"a # b" n:9 n:5');
  assert.equal(colors('"""doc\nstring""" + \'it\\\'s\'', 'python'), 's:"""doc\nstring""" s:\'it\\\'s\'');
  assert.equal(colors('const a = `x\ny`; // done\n/* long\none */ 0xFF', 'ts'), 'k:const s:`x\ny` c:// done c:/* long\none */ n:0xFF');
  assert.equal(colors('SELECT * FROM a -- all\nwhere b = \'c\'', 'sql'), 'k:SELECT k:FROM c:-- all k:where s:\'c\'');
  assert.equal(colors('echo $#; ls # list', 'bash'), 'k:echo c:# list');
  assert.equal(colors('{"a": true, "b": 1.5e3}', 'json'), 's:"a" k:true s:"b" n:1.5e3');
  assert.deepEqual(highlight('def x', 'klingon'), [{ text: 'def x' }]);
  for (const language of ['python', 'js', 'c', 'bash', 'sql', 'json', 'css', 'html', '']) {
    const code = 'x = "open\n/* <!-- `a` \'b\' # 12.5 -- end\n"""';
    assert.equal(highlight(code, language).map(({ text }) => text).join(''), code, language);
  }
});

// The one thing that would undo all of this.
test('the app never turns text into HTML', () => {
  const files = readdirSync(new URL('../src', import.meta.url), { recursive: true }).filter((name) => /\.tsx?$/.test(name));
  assert.ok(files.length > 5);
  for (const name of files) {
    const code = readFileSync(new URL(`../src/${name}`, import.meta.url), 'utf8');
    assert.doesNotMatch(code, /dangerouslySetInnerHTML|innerHTML|outerHTML|insertAdjacentHTML|document\.write|srcDoc|eval\(/i, name);
  }
});
