// The map of the sky. Every message is a star, every chat is a constellation, and chats about the same things are
// linked. All of it is worked out from the chats themselves, so the same chats always make the same sky.

export interface Point { x: number; y: number }
export interface Place extends Point { z: number }  // z is how far behind the others it is

// Random numbers that are always the same for the same text.
export function randomFrom(text: string): () => number {
  let state = 2166136261;
  for (const letter of text) state = Math.imul(state ^ letter.codePointAt(0)!, 16777619);
  return () => {
    state = (state + 0x6d2b79f5) | 0;
    let mixed = Math.imul(state ^ (state >>> 15), state | 1);
    mixed ^= mixed + Math.imul(mixed ^ (mixed >>> 7), mixed | 61);
    return ((mixed ^ (mixed >>> 14)) >>> 0) / 4294967296;
  };
}

export const colorsOfStars = 5;
export const colorOf = (id: string) => Math.floor(randomFrom(`color ${id}`)() * colorsOfStars);

const mostStars = 60;  // more would only be a blot

const sideOf = (a: Point, b: Point, c: Point) => Math.sign((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x));
const cross = (a: Point, b: Point, c: Point, d: Point) => sideOf(a, b, c) !== sideOf(a, b, d) && sideOf(c, d, a) !== sideOf(c, d, b);

// Where the stars of a chat are, in the order of its messages. A new message adds a star and leaves the others
// where they are. Every star is about 1 away from the one before.
export function shapeOf(id: string, messages: number): Point[] {
  const random = randomFrom(id);
  const points: Point[] = [{ x: 0, y: 0 }];
  let direction = random() * 2 * Math.PI;
  while (points.length < Math.min(messages, mostStars)) {
    const last = points.at(-1)!;
    let best = { point: last, direction, room: -Infinity };
    // Looks for a place with some room around it, without crossing a line that is there already.
    for (let i = 0; i < 14 && best.room < 0.62; ++i) {
      const turned = direction + (random() - 0.5) * (2.2 + i * 0.3), length = 0.7 + random() * 0.6;
      const point = { x: last.x + Math.cos(turned) * length, y: last.y + Math.sin(turned) * length };
      let room = Math.min(...points.map(({ x, y }) => Math.hypot(point.x - x, point.y - y)));
      for (let j = 1; j < points.length - 1; ++j) if (cross(points[j - 1]!, points[j]!, last, point)) room -= 1;
      if (room > best.room) best = { point, direction: turned, room };
    }
    points.push(best.point);
    direction = best.direction;
  }
  return points;
}

// Words that turn up in any question and say nothing about its subject.
const usual = new Set(`add all and any are ask bad big but buy can cut day def did end far few for get got had has her him his how int its let lot low may new not now off old one our out
  own per put ran run saw say see set she sit six str ten the too try two use was way who why won yes yet you about above after again also always another answer around based because been before being best better between both came come
  could describe detail different does doing done down each easy even ever every everything example examples explain feel find first five following four from
  full gave general give given goes going good great have having hello help here high idea ideas important include including into just keep kind know large last
  less like list little long look made main make making many maybe mean means might more most much must name need never next nice often once only other others over
  part people please possible provide question quick quickly rather really right same several short should show simple small some someone something start still such
  sure take tell than thank thanks that their them then there these they thing things think this those three through time tips today together under until upon used
  useful using various very want wants ways well were what when where which while will with within without word words work works would write years your yours yourself`.split(/\s+/));

const segmenter = new Intl.Segmenter(undefined, { granularity: 'word' });

interface Word { times: number; spelling: string }

// The same for one and for many, such as planets, stories, volcanoes and boxes. It only has to match, not to be right.
const rootOf = (word: string) => (/^[a-z]{4,}$/.test(word) ? word.replace(/(x|ch|sh|ss)es$/, '$1').replace(/([^su])s$/, '$1').replace(/ie$/, 'y').replace(/oe$/, 'o') : word);

// How often each word that may be a subject turns up. A word is spelled the way it is
// in the text, because France has a capital letter and sleep only has one at the start of a sentence.
function subjectsIn(text: string): Map<string, Word> {
  const found = new Map<string, Word>();
  for (const { segment: written, isWordLike } of segmenter.segment(text)) {
    const segment = written.toLowerCase();
    if (!isWordLike || /\d/.test(segment) || usual.has(segment)) continue;
    const word = rootOf(segment);
    // Two letters are little in English, but two signs are a whole word in Chinese.
    if (usual.has(word) || word.length < (/^[\p{Script=Han}\p{Script=Hiragana}\p{Script=Katakana}\p{Script=Hangul}]+$/u.test(word) ? 2 : 3)) continue;
    const before = found.get(word);
    found.set(word, { times: (before?.times ?? 0) + 1, spelling: before && before.spelling === before.spelling.toLowerCase() ? before.spelling : written });
  }
  return found;
}

export interface Subject { id: string; asked: string; said: string }  // `said` is what the model answered
export interface Link { from: string; to: string; word: string }

// Taking texts apart is slow, and most chats are the same as a moment ago.
const known = new Map<string, Subject & { words: Map<string, Word>; heard: string[] }>();
function wordsOf({ id, asked, said }: Subject) {
  const before = known.get(id);
  if (before && before.asked === asked && before.said === said) return before;
  // The model says a lot in passing. A word is only a subject of its answer if it comes back to it.
  const heard = [...subjectsIn(said)].filter(([, { times }]) => times >= 3).map(([word]) => word);
  const words = { id, asked, said, words: subjectsIn(asked), heard };
  known.set(id, words);
  return words;
}

const mostLinks = 3;  // for each chat, or everything would be linked with everything

// Links the chats that share a subject, and tells which word it is.
export function linksBetween(chats: Subject[]): Link[] {
  const spread = new Map<string, number>();  // in how many chats a word is
  const spellings = new Map<string, string>();
  const subjects = chats.map((chat) => {
    const { words: asked, heard } = wordsOf(chat), words = new Map<string, number>();
    for (const [word, { spelling }] of asked) {
      words.set(word, 3);
      if (spellings.get(word) !== spellings.get(word)?.toLowerCase() || !spellings.has(word)) spellings.set(word, spelling);
    }
    for (const word of heard) words.set(word, (words.get(word) ?? 0) + 1);
    for (const word of words.keys()) spread.set(word, (spread.get(word) ?? 0) + 1);
    return words;
  });
  const possible: (Link & { strength: number })[] = [];
  for (let i = 0; i < chats.length; ++i) {
    for (let j = i + 1; j < chats.length; ++j) {
      let strength = 0, best = 0, word = '';
      for (const [shared, weight] of subjects[i]!) {
        const other = subjects[j]!.get(shared);
        if (!other || weight + other < 4) continue;  // at least one of the two was asked about it
        // The fewer chats have a word, the more it says.
        const worth = (weight + other) / Math.log2(1 + spread.get(shared)!);
        strength += worth;
        if (worth > best) [best, word] = [worth, shared];
      }
      if (word) possible.push({ from: chats[i]!.id, to: chats[j]!.id, word, strength });
    }
  }
  possible.sort((a, b) => b.strength - a.strength);
  const links: Link[] = [], used = new Map<string, number>();
  for (const { from, to, word } of possible) {
    if ((used.get(from) ?? 0) >= mostLinks || (used.get(to) ?? 0) >= mostLinks) continue;
    links.push({ from, to, word: spellings.get(word)! });
    for (const id of [from, to]) used.set(id, (used.get(id) ?? 0) + 1);
  }
  return links;
}

// Spreads the chats over the sky, the oldest one in the middle. They push each other away, and links pull.
// Neighbours end up about 1 apart. `aspect` is how much wider than high the window is.
export function placesOf(ids: string[], links: Link[], aspect: number): Map<string, Place> {
  const wide = Math.min(1.6, Math.max(0.65, Math.sqrt(aspect)));
  // Names are wide, so chats need more room next to each other than above each other, most of all on a phone.
  const nameWidth = aspect < 1 ? 1.9 : 1.35;
  const places = ids.map((id, i) => {
    const random = randomFrom(`place ${id}`), angle = i * 2.399963 + random() * 0.7, distance = 0.95 * Math.sqrt(i);
    return { x: Math.cos(angle) * distance * wide * 1.1, y: (Math.sin(angle) * distance * 1.1) / wide, z: (random() - 0.5) * 1.5 };
  });
  const indexOf = new Map(ids.map((id, i) => [id, i]));
  const pairs = links.map(({ from, to }) => [indexOf.get(from), indexOf.get(to)] as const).filter((pair): pair is [number, number] => pair[0] !== undefined && pair[1] !== undefined);
  const rounds = ids.length < 150 ? 160 : 40;
  for (let round = 0; round < rounds; ++round) {
    const step = 0.12 * (1 - round / rounds);
    const push = places.map(() => ({ x: 0, y: 0 }));
    for (let i = 0; i < places.length; ++i) {
      for (let j = i + 1; j < places.length; ++j) {
        const dx = (places[i]!.x - places[j]!.x) / nameWidth, dy = places[i]!.y - places[j]!.y, distance = Math.hypot(dx, dy) || 0.01;
        if (distance > 1.15) continue;
        const force = (1.15 - distance) / distance;
        push[i]!.x += dx * force; push[i]!.y += dy * force;
        push[j]!.x -= dx * force; push[j]!.y -= dy * force;
      }
    }
    for (const [i, j] of pairs) {
      const dx = places[j]!.x - places[i]!.x, dy = places[j]!.y - places[i]!.y, distance = Math.hypot(dx, dy) || 0.01;
      const force = Math.max(0, distance - 1.2) / distance * 0.5;
      push[i]!.x += dx * force; push[i]!.y += dy * force;
      push[j]!.x -= dx * force; push[j]!.y -= dy * force;
    }
    places.forEach((place, i) => { place.x += (push[i]!.x - place.x * 0.03) * step * 3; place.y += (push[i]!.y - place.y * 0.03) * step * 3; });
  }
  // Fills the window, whatever its shape is.
  const span = (values: number[]) => Math.max(0.5, Math.max(...values) - Math.min(...values));
  const missing = aspect / (span(places.map(({ x }) => x)) / span(places.map(({ y }) => y)));
  for (const place of places) {
    place.x *= Math.min(1.7, Math.max(1, missing));
    place.y *= Math.min(1.7, Math.max(1, 1 / missing));
  }
  return new Map(ids.map((id, i) => [id, places[i]!]));
}
