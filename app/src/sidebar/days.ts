import type { ChatSummary } from '../engine/api.ts';

// Names the days that a chat was last used on, seen from `now`.
function nameOf(day: Date, now: Date): string {
  // Midnight to midnight, because a chat from last night is from yesterday even if that was an hour ago.
  // Rounding is needed twice a year, when a day has 23 or 25 hours.
  const midnight = (date: Date) => new Date(date.getFullYear(), date.getMonth(), date.getDate()).getTime();
  const days = Math.round((midnight(now) - midnight(day)) / 86_400_000);
  if (days <= 0) return 'Today';
  if (days === 1) return 'Yesterday';
  if (days <= 7) return 'Last 7 days';
  if (days <= 30) return 'Last 30 days';
  return day.toLocaleDateString('en', { month: 'long', year: 'numeric' });
}

// The chats of each day together. They have to come with the latest one first.
export function groupsOf(chats: ChatSummary[], now = new Date()): { name: string; chats: ChatSummary[] }[] {
  const groups: { name: string; chats: ChatSummary[] }[] = [];
  for (const chat of chats) {
    const name = nameOf(new Date(chat.updated * 1000), now);
    if (groups.at(-1)?.name === name) groups.at(-1)!.chats.push(chat);
    else groups.push({ name, chats: [chat] });
  }
  return groups;
}
