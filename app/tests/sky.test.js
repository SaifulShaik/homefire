// How chats become a sky.
import assert from 'node:assert/strict';
import { test } from 'node:test';
import { colorOf, colorsOfStars, linksBetween, placesOf, shapeOf } from '../src/sky/world.ts';

const chat = (id, asked, said = '') => ({ id, asked, said });
const distance = (one, other) => Math.hypot(one.x - other.x, one.y - other.y);

test('a chat keeps its constellation, and every message adds a star', () => {
  for (const id of ['a', 'b', '2026-12-25-abc', '🔥']) {
    const shape = shapeOf(id, 40);
    assert.deepEqual(shapeOf(id, 40), shape);
    for (const messages of [1, 2, 17, 39]) assert.deepEqual(shapeOf(id, messages), shape.slice(0, messages));
    for (let i = 1; i < shape.length; ++i) assert.ok(distance(shape[i], shape[i - 1]) > 0.6 && distance(shape[i], shape[i - 1]) < 1.4);
    assert.ok(colorOf(id) >= 0 && colorOf(id) < colorsOfStars);
  }
  assert.notDeepEqual(shapeOf('a', 5), shapeOf('b', 5));
  assert.equal(shapeOf('a', 5000).length, 60, 'a very long chat does not become a blot');
});

test('links chats that were asked about the same thing', () => {
  const links = linksBetween([
    chat('paris', 'What is the capital of France?'),
    chat('wine', 'Which wines come from France?'),
    chat('sea', 'Why is the sea salty?'),
    chat('poem', 'Write a poem about the sea'),
    chat('alone', 'How do I tie a tie?'),
  ]);
  assert.deepEqual(links.map(({ from, to, word }) => [from, to, word]).toSorted(), [['paris', 'wine', 'France'], ['sea', 'poem', 'sea']]);
});

test('ordinary words link nothing', () => {
  assert.deepEqual(linksBetween([chat('a', 'Can you please explain how this works?'), chat('b', 'Please explain what you would do first'), chat('c', 'Give me 10 examples in 2024'), chat('d', 'Tell me about 10 things in 2024')]), []);
});

test('a word counts in another number, another case and another language', () => {
  const wordOf = (one, other) => linksBetween([chat('a', one), chat('b', other)])[0]?.word;
  assert.equal(wordOf('Which planet is the largest?', 'how do PLANETS form'), 'planet');
  assert.equal(wordOf('Python loops', 'python lists'), 'python');
  for (const [one, many] of [['story', 'stories'], ['volcano', 'volcanoes'], ['box', 'boxes'], ['movie', 'movies'], ['shoe', 'shoes'], ['glass', 'glasses'], ['cat', 'cats']]) assert.ok(wordOf(`The ${one}`, `Two ${many}`), many);
  assert.equal(wordOf('¿Qué es la economía?', 'Historia de la economía'), 'economía');
  assert.ok(wordOf('東京の天気', '東京の歴史'));
});

test('what the model says only counts if it keeps coming back to it', () => {
  const asked = chat('a', 'How do volcanoes work?');
  assert.deepEqual(linksBetween([asked, chat('b', 'Tell me about Iceland', 'It has one volcano.')]), []);
  assert.equal(linksBetween([asked, chat('b', 'Tell me about Iceland', 'A volcano here, a volcano there, and one more volcano.')]).length, 1);
});

test('no chat is linked with everything', () => {
  const links = linksBetween(Array.from({ length: 20 }, (_, i) => chat(`${i}`, `Cooking question number ${i}`)));
  for (let i = 0; i < 20; ++i) assert.ok(links.filter(({ from, to }) => from === `${i}` || to === `${i}`).length <= 3);
});

test('chats have room around them, linked ones are close, and the same chats make the same sky', () => {
  const ids = Array.from({ length: 40 }, (_, i) => `chat ${i}`), links = [{ from: 'chat 0', to: 'chat 39', word: '' }, { from: 'chat 3', to: 'chat 38', word: '' }];
  for (const aspect of [0.6, 1, 1.8]) {
    const places = placesOf(ids, links, aspect), all = [...places.values()];
    assert.deepEqual(placesOf(ids, links, aspect), places);
    for (const [i, one] of all.entries()) for (const other of all.slice(i + 1)) assert.ok(distance(one, other) > 0.5, 'nobody is on top of somebody else');
    const usual = all.flatMap((one, i) => all.slice(i + 1).map((other) => distance(one, other))).toSorted((a, b) => a - b);
    for (const { from, to } of links) assert.ok(distance(places.get(from), places.get(to)) < usual[Math.floor(usual.length / 4)], 'linked chats are close');
    const width = Math.max(...all.map(({ x }) => x)) - Math.min(...all.map(({ x }) => x)), height = Math.max(...all.map(({ y }) => y)) - Math.min(...all.map(({ y }) => y));
    assert.ok(Math.abs(Math.log(width / height / aspect)) < 0.3, 'the sky has the shape of the window');
  }
  for (const few of [[], ['a'], ['a', 'b']]) for (const { x, y, z } of placesOf(few, [], 1.5).values()) assert.ok([x, y, z].every(Number.isFinite));
});

test('is quick, even with hundreds of chats', () => {
  const words = 'river mountain engine violin harbor garden comet bridge castle forest'.split(' ');
  const many = Array.from({ length: 300 }, (_, i) => chat(`many ${i}`, `Question ${i} about a ${words[i % 10]} near the ${words[(i * 7 + 3) % 10]}`, 'Some words of an answer that goes on for a while. '.repeat(40)));
  linksBetween(many);
  // Counts the processor's work for this, not the time on the clock: the other tests run at the same moment.
  const times = Array.from({ length: 5 }, () => {
    const start = process.cpuUsage();
    placesOf(many.map(({ id }) => id), linksBetween(many), 1.5);
    const { user, system } = process.cpuUsage(start);
    return (user + system) / 1000;
  });
  assert.ok(Math.min(...times) < 150, `took ${times.map(Math.round)} ms`);
});
