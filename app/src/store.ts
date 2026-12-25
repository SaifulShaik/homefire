import { Chats } from './chat/chats.ts';
import { Api } from './engine/api.ts';

// There is one engine, so there is one of each of these for the whole app.
export const api = new Api();
export const chats = new Chats(api);
