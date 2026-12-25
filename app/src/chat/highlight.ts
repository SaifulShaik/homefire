// Colors code. This knows no grammar. It only tells comments, texts, numbers and keywords apart, which is most
// of what helps the eye.

export type Kind = 'comment' | 'string' | 'number' | 'keyword';
export interface Piece {
  text: string;
  kind?: Kind;
}

const quoted = String.raw`"(?:\\.|[^"\\\n])*"?|'(?:\\.|[^'\\\n])*'?`;
const slashes = String.raw`\/\/[^\n]*|\/\*[^]*?(?:\*\/|$)`;
const hash = String.raw`#[^\n]*`;

interface Language {
  names: string;
  comment: string;
  string?: string;
  keywords: string;
  anyCase?: boolean;
}
const languages: Language[] = [
  {
    names: 'python py',
    comment: hash,
    string: String.raw`"""[^]*?(?:"""|$)|'''[^]*?(?:'''|$)|` + quoted,
    keywords: 'and as assert async await break case class continue def del elif else except finally for from global if import in is lambda match nonlocal not or pass raise return self try while with yield True False None',
  },
  {
    names: 'javascript js jsx typescript ts tsx mjs',
    comment: slashes,
    string: quoted + String.raw`|\x60(?:\\.|[^\x60\\])*\x60?`,
    keywords: 'any as async await boolean break case catch class const continue default delete do else enum export extends finally for from function if implements import in instanceof interface let new number of private public readonly return static string super switch this throw try type typeof var void while yield true false null undefined',
  },
  {
    names: 'c cpp c++ h hpp java csharp cs c# go golang rust rs swift kotlin kt php scala dart zig',
    comment: slashes,
    keywords: 'abstract as async auto bool boolean break case catch char class const constexpr continue default defer delete do double else enum explicit export extends extern final float fn for func fun if impl implements import in int interface internal let long loop match mod mut namespace new operator override package private protected pub public range return self short signed sizeof static string struct super switch template this throw trait try type typedef typename union unsigned use using var virtual void where while yield true false null nullptr nil None Some',
  },
  {
    names: 'bash sh shell zsh console',
    comment: String.raw`(?<![^\s])#[^\n]*`,
    keywords: 'case cd do done echo elif else esac exit export fi for function if in local read return set sudo then unset until while',
  },
  { names: 'ruby rb', comment: hash, keywords: 'and begin break case class def do else elsif end ensure false for if in module next nil not or require rescue return self super then true unless until when while yield' },
  { names: 'r', comment: hash, keywords: 'break else FALSE for function if in library next NULL repeat return TRUE while' },
  {
    names: 'sql mysql postgresql sqlite',
    comment: String.raw`--[^\n]*|\/\*[^]*?(?:\*\/|$)`,
    keywords: 'add all alter and as asc between by case count create default delete desc distinct drop else end exists foreign from full group having in index inner insert into is join key left like limit not null on or order outer primary references right select set table then union unique update values view when where with',
    anyCase: true,
  },
  { names: 'json jsonc', comment: slashes, keywords: 'true false null' },
  { names: 'yaml yml toml ini dockerfile makefile', comment: String.raw`(?<![^\s])#[^\n]*`, keywords: 'true false null yes no' },
  { names: 'css scss', comment: String.raw`\/\*[^]*?(?:\*\/|$)`, keywords: '' },
  { names: 'html xml svg', comment: String.raw`<!--[^]*?(?:-->|$)`, keywords: '' },
];

const known = new Map(languages.flatMap(({ names, comment, string = quoted, keywords, anyCase = false }) => {
  const pattern = new RegExp(`(${comment})|(${string})|((?:0[xXbB])?\\d[\\w.]*)|([A-Za-z_$][\\w$]*)`, 'g');
  const language = { pattern, keywords: new Set(keywords.split(' ')), anyCase };
  return names.split(' ').map((name) => [name, language] as const);
}));

export function highlight(code: string, language: string): Piece[] {
  const rules = known.get(language);
  if (!rules) return [{ text: code }];
  const pieces: Piece[] = [];
  let end = 0;
  for (const match of code.matchAll(rules.pattern)) {
    const [text, comment, string, number, word] = match;
    const isKeyword = word !== undefined && rules.keywords.has(rules.anyCase ? word.toLowerCase() : word);
    const kind = comment !== undefined ? 'comment' : string !== undefined ? 'string' : number !== undefined ? 'number' : isKeyword ? 'keyword' : null;
    if (!kind) continue;
    if (match.index > end) pieces.push({ text: code.slice(end, match.index) });
    pieces.push({ text, kind });
    end = match.index + text.length;
  }
  if (end < code.length) pieces.push({ text: code.slice(end) });
  return pieces;
}
