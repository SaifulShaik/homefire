const longest = 48;  // letters, so that the title always has fewer than the 200 bytes that the engine allows

// Names a chat after its first question: the first line with something in it, cut at the end of a word.
export function titleFrom(question: string): string {
  const lines = question.split('\n').map((line) => line.replace(/^[\s#>*`-]+/, '').replace(/\s+/g, ' ').trimEnd());
  const line = lines.find(Boolean);
  if (!line) return 'New chat';
  const letters = Array.from(line);
  if (letters.length <= longest) return line;
  const start = letters.slice(0, longest).join('');
  const lastSpace = start.lastIndexOf(' ');
  return `${lastSpace > 0 ? start.slice(0, lastSpace) : start}…`;
}
