import { useState } from 'react';
import { usePrefersDark } from './media.ts';
import { recall, remember } from './memory.ts';

// Day or night. Without a choice, the app follows the computer. styles.css does the rest.
export type Theme = 'light' | 'dark';

function choose(theme: Theme | null) {
  if (theme) document.documentElement.dataset.theme = theme;
  else delete document.documentElement.dataset.theme;
  remember('theme', theme);
}

function chosen(): Theme | null {
  const theme = recall('theme');
  return theme === 'light' || theme === 'dark' ? theme : null;
}

// Has to run before anything is drawn, or the page would flash up in the wrong colors.
export const applyTheme = () => choose(chosen());

export function useTheme(): { theme: Theme; switchTheme: () => void } {
  const [choice, setChoice] = useState(chosen);
  const system: Theme = usePrefersDark() ? 'dark' : 'light';
  const theme = choice ?? system;
  const switchTheme = () => {
    const other = theme === 'dark' ? 'light' : 'dark';
    // Going back to what the computer uses means following it again.
    const next = other === system ? null : other;
    choose(next);
    setChoice(next);
  };
  return { theme, switchTheme };
}
