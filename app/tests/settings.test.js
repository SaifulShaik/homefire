// The settings, with the real engine but without a browser.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { after, before, test } from 'node:test';
import { placeIn } from '../src/address.ts';
import { Chats } from '../src/chat/chats.ts';
import { Api } from '../src/engine/api.ts';
import { fileSize, memorySize, stateOf, timeLeft } from '../src/models/about.ts';
import { limits, settingsFrom, usual } from '../src/settings/settings.ts';
import { startEngine, until } from './support/engine.js';

let engine, api;
before(async () => {
  engine = await startEngine();
  api = new Api(engine.url);
});
after(() => engine.close());

async function answerWith(settings, question = 'is 42', earlier = null) {
  const chats = new Chats(api, () => ({ ...usual, ...settings }));
  const id = earlier ?? await chats.ask(null, question);
  if (earlier) {
    await chats.open(earlier);
    await chats.ask(earlier, question);
  }
  await until(() => chats.read().conversations[id].writing === null && !chats.saves.has(id), 'the end of the answer');
  return { id, answer: chats.read().conversations[id].messages.at(-1), asked: engine.asked.at(-1) };
}

test('what the browser remembers is only used if it makes sense', () => {
  assert.deepEqual(settingsFrom(null), usual);
  const mine = { instructions: 'Be brief.', temperature: 1.5, topP: 0.5, topK: 40, longest: 100, seed: 7 };
  assert.deepEqual(settingsFrom(JSON.stringify(mine)), mine);
  for (const broken of ['', '{', 'null', '3', '[]', '"text"']) assert.deepEqual(settingsFrom(broken), usual, broken);
  assert.deepEqual(settingsFrom(JSON.stringify({ instructions: 5, temperature: 3, topP: 0, topK: 1.5, longest: 0, seed: -1, other: true })), usual);
  assert.deepEqual(settingsFrom(JSON.stringify({ temperature: '1', topK: null, seed: null, longest: 9000 })), usual);
  assert.equal(settingsFrom(JSON.stringify({ instructions: 'x'.repeat(9000) })).instructions.length, 4000);
});

test('the usual settings are the ones of the engine', async () => {
  const table = readFileSync(new URL('../../docs/api.md', import.meta.url), 'utf8');
  for (const [name, value] of [['temperature', usual.temperature], ['top_p', usual.topP], ['top_k', usual.topK], ['max_tokens', usual.longest]]) {
    assert.match(table, new RegExp(`^\\| \`${name}\` \\| ${value} \\|`, 'm'));
  }
  const ask = async (more) => (await (await fetch(`${engine.url}/v1/chat/completions`, { method: 'POST', headers: { 'Content-Type': 'application/json' }, body: JSON.stringify({ messages: [{ role: 'user', content: 'is 42' }], seed: 5, ...more }) })).json()).choices[0].message.content;
  assert.equal(await ask({}), await ask({ temperature: usual.temperature, top_p: usual.topP, top_k: usual.topK, max_tokens: usual.longest }));
});

test('every setting reaches the engine', async () => {
  const { answer, asked } = await answerWith({ instructions: ' Be brief. ', temperature: 1.5, topP: 0.5, topK: 40, longest: 7, seed: 9 });
  assert.deepEqual(asked.messages, [{ role: 'system', content: 'Be brief.' }, { role: 'user', content: 'is 42' }]);
  assert.deepEqual([asked.temperature, asked.top_p, asked.top_k, asked.max_tokens, asked.seed], [1.5, 0.5, 40, 7, 9]);
  assert.equal(answer.completion_tokens, 7);
  assert.equal(answer.finish_reason, 'length');
});

test('the smallest and largest numbers are allowed, here and by the engine', async () => {
  for (const end of [0, 1]) {
    const extreme = { ...usual, ...Object.fromEntries(['temperature', 'topP', 'topK', 'longest', 'seed'].map((name) => [name, limits[name][end]])) };
    assert.deepEqual(settingsFrom(JSON.stringify(extreme)), extreme);
    const { answer } = await answerWith(extreme);
    assert.notEqual(answer.finish_reason, 'failed');
    assert.ok(answer.content);
  }
  const { answer } = await answerWith({ instructions: 'é'.repeat(limits.instructions), longest: 1 });
  assert.notEqual(answer.finish_reason, 'failed', 'the longest instructions too');
});

test('without instructions and seed, neither is sent', async () => {
  const { asked } = await answerWith({ instructions: '  \n ' });
  assert.deepEqual(asked.messages, [{ role: 'user', content: 'is 42' }]);
  assert.equal('seed' in asked, false);
});

test('the same seed gives the same answer again', async () => {
  const wild = { temperature: 1.8, topP: 1, longest: 40 };
  const [one, two, other] = [await answerWith({ ...wild, seed: 3 }), await answerWith({ ...wild, seed: 3 }), await answerWith({ ...wild, seed: 4 })];
  assert.equal(one.answer.content, two.answer.content);
  assert.notEqual(one.answer.content, other.answer.content);
});

test('instructions count for old chats too, and are not saved with them', async () => {
  const { id } = await answerWith({ longest: 5 });
  const { asked } = await answerWith({ longest: 5, instructions: 'Be kind.' }, 'and 43', id);
  assert.deepEqual(asked.messages.map(({ role }) => role), ['system', 'user', 'assistant', 'user']);
  assert.deepEqual((await api.openChat(id)).messages.map(({ role }) => role), ['user', 'assistant', 'user', 'assistant']);
});

test('a chat with its own instructions keeps them', async () => {
  const { id } = await api.createChat('Mine', [{ role: 'system', content: 'Speak like a pirate.' }, { role: 'user', content: 'is 1' }, { role: 'assistant', content: 'Aye' }]);
  const { asked } = await answerWith({ longest: 5, instructions: 'Be kind.' }, 'is 2', id);
  assert.deepEqual(asked.messages.filter(({ role }) => role === 'system'), [{ role: 'system', content: 'Speak like a pirate.' }]);
});

test('the address says which page is open', () => {
  assert.deepEqual(placeIn('#/chat/0123456789abcdef'), { chat: '0123456789abcdef', page: null });
  assert.deepEqual(placeIn('#/models'), { chat: null, page: 'models' });
  assert.deepEqual(placeIn('#/settings'), { chat: null, page: 'settings' });
  for (const other of ['', '#/', '#/chat/0123', '#/chat/../models', '#/models/x', '#/other']) assert.deepEqual(placeIn(other), { chat: null, page: null }, other);
});

test('sizes and times are easy to read', () => {
  assert.deepEqual([271169733, 3424886285, 1500].map(fileSize), ['271 MB', '3.42 GB', '0 MB']);
  assert.deepEqual([538121104, 8589934592, 6845555904].map(memorySize), ['0.5 GB', '8 GB', '6.4 GB']);
  assert.deepEqual([[1e6, 1e7], [5e8, 1e7], [3e9, 1e7], [3e10, 2e6]].map(([bytes, speed]) => timeLeft(bytes, speed)), ['about 1 s left', 'about 50 s left', 'about 5 min left', 'about 4 hours left']);
});

test('what can be done with a model', () => {
  const model = { name: 'A', status: 'installed', downloaded_bytes: 5 }, ready = { status: 'ready', model: 'A' };
  assert.equal(stateOf(model, ready), 'in use');
  assert.equal(stateOf(model, { status: 'loading', model: 'A' }), 'loading');
  for (const engine of [{ status: 'ready', model: 'B' }, { status: 'failed', model: 'A' }, { status: 'no_model', model: null }]) assert.equal(stateOf(model, engine), 'installed');
  assert.equal(stateOf({ ...model, status: 'downloading' }, ready), 'downloading');
  assert.equal(stateOf({ ...model, status: 'not_installed' }, ready), 'started');
  assert.equal(stateOf({ ...model, status: 'not_installed', downloaded_bytes: 0 }, ready), 'missing');
});
