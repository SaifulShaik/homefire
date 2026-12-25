import { Chats } from './chat/chats.ts';
import { Api } from './engine/api.ts';
import { SettingsStore } from './settings/settings.ts';

// There is one engine, so there is one of each of these for the whole app.
export const api = new Api();
export const settings = new SettingsStore();
export const chats = new Chats(api, settings.read);
