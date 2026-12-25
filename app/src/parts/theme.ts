import { useLayoutEffect, useState } from 'react';
import { useSystemIsLight } from './media.ts';
import { recall, remember } from './memory.ts';

// Day or night. The app is about the night sky, so it starts with that. styles.css does the rest.
export type Theme = 'light' | 'dark';
export type Choice = Theme | 'system';  // "system" goes along with the computer

const choices: readonly Choice[] = ['light', 'system'];
const chosen = (): Choice => choices.find((choice) => choice === recall('theme')) ?? 'dark';
const show = (theme: Theme) => { document.documentElement.dataset.theme = theme; };

// Has to run before anything is drawn, or the page would flash up in the wrong colors.
export function applyTheme() {
  const choice = chosen();
  show(choice === 'system' ? (matchMedia('(prefers-color-scheme: light)').matches ? 'light' : 'dark') : choice);
}

export function useTheme(): { theme: Theme; choice: Choice; choose: (choice: Choice) => void } {
  const [choice, setChoice] = useState(chosen);
  const systemIsLight = useSystemIsLight();
  const theme = choice === 'system' ? (systemIsLight ? 'light' : 'dark') : choice;
  useLayoutEffect(() => show(theme), [theme]);
  const choose = (choice: Choice) => {
    remember('theme', choice === 'dark' ? null : choice);
    setChoice(choice);
  };
  return { theme, choice, choose };
}
