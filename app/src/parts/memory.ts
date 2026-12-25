// Small things that this browser remembers, such as day or night. Some browsers can be set to forbid this.
// Then the app forgets them when it is closed, and everything else still works.
export function recall(name: string): string | null {
  try {
    return localStorage.getItem(name);
  } catch {
    return null;
  }
}

export function remember(name: string, value: string | null) {
  try {
    if (value === null) localStorage.removeItem(name);
    else localStorage.setItem(name, value);
  } catch {}
}
