import assert from 'node:assert/strict';
import test from 'node:test';
import { piecesOf } from '../src/dashboard/answers.ts';

const token = (bytes, chance) => ({ bytes, logprob: Math.log(chance) });
const rounded = (pieces) => pieces.map(({ text, chance }) => [text, Number(chance.toFixed(6))]);

test('tokens become pieces of text', () => {
  assert.deepEqual(rounded(piecesOf([token([72, 105], 0.5), token([32, 33], 0.25)])), [['Hi', 0.5], [' !', 0.25]]);
});

test('a character made of several tokens is one piece', () => {
  assert.deepEqual(rounded(piecesOf([token([0xf0, 0x9f], 0.5), token([0x94], 0.5), token([0xa5], 0.5), token([33], 1)])), [['\u{1f525}', 0.125], ['!', 1]]);
});

test('bytes that are no character do not stop the rest', () => {
  assert.equal(piecesOf([token([0xff], 1), token([65, 65, 65], 1), token([66], 1)]).map(({ text }) => text).join(''), '\ufffdB');
  assert.deepEqual(piecesOf([token([0xf0], 1)]), []);
});
