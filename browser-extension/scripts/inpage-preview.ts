// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

/**
 * Preview harness for the in-page UI: mounts the field icons, inline menu
 * and save prompt against a fake background (no desktop, no secrets beyond
 * the fixtures below). Query params:
 *   ?lang=ar            Arabic (RTL) fixtures
 *   ?state=locked       locked session (menu shows the unlock row)
 *   ?scene=menu-login|menu-newpassword|menu-otp|menu-locked|prompt-save|prompt-update|icon
 */
import { attachFieldIcon, closeInlineMenu, openInlineMenu, showSavePrompt } from '../src/content/ui/index';
import type { EntrySummary } from '../src/shared/contract';

const params = new URLSearchParams(location.search);
const arabic = params.get('lang') === 'ar';
const locked = params.get('state') === 'locked';
document.documentElement.lang = arabic ? 'ar' : 'en';
document.documentElement.dir = arabic ? 'rtl' : 'ltr';

const pageUrl = 'https://example.com/login';

const entries: EntrySummary[] = [
  {
    uuid: 'u-alice', title: 'Example', username: 'alice@example.com', url: pageUrl,
    group: 'Browser', database: 'Personal', hasTotp: true, hasPasskey: false,
    favorite: true, expired: false,
  },
  {
    uuid: 'u-bob', title: 'Example Forum', username: 'bob', url: 'https://forum.example.com/',
    group: 'Browser', database: 'Personal', hasTotp: false, hasPasskey: false,
    favorite: false, expired: false,
  },
];

let sessionKind: string = locked ? 'locked' : 'unlocked';

const reply = (value: unknown) => ({ ok: true, value });

const fakeChrome = {
  runtime: {
    id: 'preview',
    getURL: (path: string) => new URL(path, document.baseURI).href,
    sendMessage: async (message: Record<string, unknown>) => {
      switch (message.type) {
        case 'getSession':
          return reply({
            connection: sessionKind === 'unlocked' ? { kind: 'unlocked', databases: ['Personal'] } : { kind: sessionKind },
            protocol: 2, compatibility: 'ok',
          });
        case 'unlock':
          sessionKind = 'unlocked';
          return reply({ connection: { kind: 'unlocked', databases: ['Personal'] }, protocol: 2, compatibility: 'ok' });
        case 'siteLogins': return reply(entries);
        case 'secrets': return reply({ uuid: message.uuid, totp: '482 913', totpPeriod: 30, totpRemaining: 17, password: 'old-password-1' });
        case 'generate': return reply({ password: 'x7#Kq9mZ2w!vR4$', strengthBits: 72 });
        case 'groups':
          return reply([
            { name: 'Personal', uuid: 'root-uuid', path: '' },
            { name: 'Browser', uuid: 'browser-uuid', path: 'Browser' },
            { name: 'Work', uuid: 'work-uuid', path: 'Work' },
          ]);
        case 'saveLogin':
        case 'neverSave':
        case 'menuOpen':
        case 'menuSelect':
        case 'menuUseGenerated':
        case 'menuClose':
        case 'promptDone':
          console.info('[preview background]', message.type);
          return reply(message.type === 'saveLogin' ? { saved: true } : {});
        default:
          return reply(undefined);
      }
    },
  },
  action: { openPopup: async () => {} },
};

(window as unknown as { chrome: unknown }).chrome = fakeChrome;

const byId = (id: string) => document.getElementById(id) as HTMLInputElement;

attachFieldIcon(byId('login-username'), 'username', () => openInlineMenu(byId('login-username'), 'username', pageUrl));
attachFieldIcon(byId('login-password'), 'password', () => openInlineMenu(byId('login-password'), 'password', pageUrl));
attachFieldIcon(byId('signup-password'), 'newPassword', () => openInlineMenu(byId('signup-password'), 'newPassword', pageUrl));
attachFieldIcon(byId('otp-code'), 'otp', () => openInlineMenu(byId('otp-code'), 'otp', pageUrl));

const scene = params.get('scene');
requestAnimationFrame(() => {
  switch (scene) {
    case 'menu-login':
      byId('login-password').focus();
      openInlineMenu(byId('login-password'), 'password', pageUrl);
      break;
    case 'menu-newpassword':
      byId('signup-password').focus();
      openInlineMenu(byId('signup-password'), 'newPassword', pageUrl);
      break;
    case 'menu-otp':
      byId('otp-code').focus();
      openInlineMenu(byId('otp-code'), 'otp', pageUrl);
      break;
    case 'menu-locked':
      try { sessionStorage.setItem('qafl-preview-state', 'locked'); } catch {}
      sessionKind = 'locked';
      byId('login-password').focus();
      openInlineMenu(byId('login-password'), 'password', pageUrl);
      break;
    case 'prompt-save':
      showSavePrompt({ site: 'example.com', url: pageUrl, username: 'alice@example.com', password: 'N3w!pass phrase' });
      break;
    case 'prompt-update':
      showSavePrompt({
        site: 'example.com', url: pageUrl, username: 'alice@example.com',
        password: 'N3w!pass phrase', updateUuid: 'u-alice',
      });
      break;
    case 'icon':
      byId('login-password').focus();
      break;
    default:
      closeInlineMenu();
  }
});
