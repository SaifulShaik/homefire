import { Component, type ReactNode, StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { App } from './App.tsx';
import { LampButton } from './parts/buttons.tsx';
import { Notice } from './parts/Notice.tsx';
import { applyTheme } from './parts/theme.ts';
import './styles.css';

// If the app itself has a mistake, the page would otherwise just turn blank.
class LastResort extends Component<{ children: ReactNode }, { problem: string | null }> {
  override state = { problem: null };
  static getDerivedStateFromError = (error: unknown) => ({ problem: String(error) });
  override render() {
    if (!this.state.problem) return this.props.children;
    return (
      <main className="mx-auto max-w-166 p-8">
        <Notice action={<LampButton onClick={() => location.reload()}>Reload</LampButton>}>Something in this page is broken. Your saved chats are safe. ({this.state.problem})</Notice>
      </main>
    );
  }
}

applyTheme();
createRoot(document.getElementById('app')!).render(<StrictMode><LastResort><App /></LastResort></StrictMode>);
