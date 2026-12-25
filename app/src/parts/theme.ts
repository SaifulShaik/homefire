import { useState } from 'react';
import { recall, remember } from './memory.ts';

// Day or night. The app is about the night sky, so it starts with that. styles.css does the rest.
export type Theme = 'light' | 'dark';

const chosen = (): Theme => (recall('theme') === 'light' ? 'light' : 'dark');

// Has to run before anything is drawn, or the page would flash up in the wrong colors.
export const applyTheme = () => { document.documentElement.dataset.theme = chosen(); };

export function useTheme(): { theme: Theme; switchTheme: () => void } {
  const [theme, setTheme] = useState(chosen);
  const switchTheme = () => {
    remember('theme', theme === 'dark' ? 'light' : null);
    applyTheme();
    setTheme(chosen());
  };
  return { theme, switchTheme };
}
