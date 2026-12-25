import type { Answer, Message, Question } from '../engine/api.ts';

// A question with its answer. Chats that other programs saved can also have one without the other.
export interface Exchange {
  index: number;  // where it starts in the list of messages
  question: Question | null;
  answer: Answer | null;
}

export function exchangesOf(messages: Message[]): Exchange[] {
  const exchanges: Exchange[] = [];
  messages.forEach((message, index) => {
    const last = exchanges.at(-1);
    if (message.role !== 'assistant') exchanges.push({ index, question: message, answer: null });
    else if (last?.question?.role === 'user' && !last.answer) last.answer = message;
    else exchanges.push({ index, question: null, answer: message });
  });
  return exchanges;
}
