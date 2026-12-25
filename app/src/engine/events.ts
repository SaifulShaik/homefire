// Reads server-sent events: lines that start with "data: ", each followed by an empty line. The network cuts
// the stream into pieces wherever it likes, also in the middle of a line or of a character.
export async function* readEvents(stream: ReadableStream<Uint8Array>): AsyncGenerator<string> {
  const reader = stream.getReader();
  const decoder = new TextDecoder();
  let rest = '';
  try {
    while (true) {
      const { done, value } = await reader.read();
      if (done) return;
      const events = (rest + decoder.decode(value, { stream: true })).split('\n\n');
      rest = events.pop() ?? '';
      for (const event of events) if (event.startsWith('data: ')) yield event.slice(6);
    }
  } finally {
    // Closes the connection if nobody wants the rest. That is what makes the engine stop.
    await reader.cancel().catch(() => {});
  }
}
