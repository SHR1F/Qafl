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

import type { SessionState } from '../shared/contract';
import { el, icon, type PopupEnv } from './kit';

/** The compatibility notice card; null when the versions are fine or unknown. */
export function versionCard(session: SessionState, env: PopupEnv): HTMLElement | null {
  if (session.compatibility === 'desktopTooOld') {
    return el(
      'div',
      'version-card',
      el('strong', '', env.t('versionDesktopTooOldTitle')),
      el('p', '', env.t('versionDesktopTooOldBody')),
    );
  }
  if (session.compatibility === 'extensionTooOld') {
    return el(
      'div',
      'version-card',
      el('strong', '', env.t('versionExtensionTooOldTitle')),
      el('p', '', env.t('versionExtensionTooOldBody')),
    );
  }
  return null;
}

/** The full-body cards for the disconnected, unassociated and locked states. */
export function renderState(container: HTMLElement, session: SessionState, env: PopupEnv): void {
  container.className = 'state-wrap';
  container.removeAttribute('role');
  container.removeAttribute('aria-label');
  container.replaceChildren();

  if (session.connection.kind === 'disconnected') {
    const retry = el('button', 'primary state-action', env.t('tryAgain'));
    retry.type = 'button';
    retry.id = 'state-action';
    retry.addEventListener('click', () => void env.refreshSession().catch(() => env.toast(env.t('connectError'), true)));
    const steps = el(
      'ol',
      'state-steps',
      el('li', '', env.t('stepInstall')),
      el('li', '', env.t('stepEnable')),
      el('li', '', env.t('stepReturn')),
    );
    container.append(
      el('div', 'state-card', el('h2', 'state-title', env.t('connectDesktopTitle')), steps, retry),
    );
    return;
  }

  if (session.connection.kind === 'unassociated') {
    const database = session.connection.databaseName ?? env.t('desktopName');
    const connect = el('button', 'primary state-action', env.t('connect'));
    connect.type = 'button';
    connect.id = 'state-action';
    connect.addEventListener('click', () => void env.connect().catch(() => env.toast(env.t('connectError'), true)));
    container.append(
      el('div', 'state-card', el('h2', 'state-title', env.t('connectBrowserTo', { database })), connect),
    );
    return;
  }

  if (session.connection.kind === 'locked') {
    const unlock = el('button', 'primary state-action', env.t('unlockQafl'));
    unlock.type = 'button';
    unlock.id = 'state-action';
    unlock.addEventListener('click', () => void env.unlock().catch(() => env.toast(env.t('unlockError'), true)));
    const glyph = el('span', 'state-glyph', icon('lock', 26));
    container.append(
      el('div', 'state-card', glyph, el('h2', 'state-title', env.t('lockedTitle')), unlock),
    );
  }
}
