import { useSyncExternalStore } from 'react';

// How likely the model thought each token of its latest answers. Only this window knows it: saved chats don't.
export interface Token {
  bytes: number[];
  logprob: number;
}
export interface Piece {
  text: string;
  chance: number;  // from 0 to 1
}
export interface TokenAnswer {
  id: number;
  question: string;
  pieces: Piece[];
}

const most = 12;
let answers: TokenAnswer[] = [];
let last = 0;
const listeners = new Set<() => void>();

// A character can consist of several tokens. These are shown as one piece, with the chance of all of them together.
export function piecesOf(tokens: Token[]): Piece[] {
  const pieces: Piece[] = [];
  let bytes: number[] = [], logprob = 0;
  for (const token of tokens) {
    bytes.push(...token.bytes);
    logprob += token.logprob;
    try {
      pieces.push({ text: new TextDecoder('utf-8', { fatal: true, ignoreBOM: true }).decode(new Uint8Array(bytes)), chance: Math.exp(logprob) });
    } catch {
      if (bytes.length < 4) continue;  // no character is longer, so this one will never be complete
      pieces.push({ text: '\ufffd', chance: Math.exp(logprob) });
    }
    bytes = [];
    logprob = 0;
  }
  return pieces;
}

export function noteAnswer(question: string, tokens: Token[]) {
  if (tokens.length === 0) return;
  answers = [{ id: ++last, question, pieces: piecesOf(tokens) }, ...answers].slice(0, most);
  for (const listener of listeners) listener();
}

const subscribe = (listener: () => void) => {
  listeners.add(listener);
  return () => void listeners.delete(listener);
};
export const useAnswers = () => useSyncExternalStore(subscribe, () => answers);
