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

import { request, type SessionState } from '../shared/contract';
import { doorLattice, doorLock } from '../shared/door';
import { endMotion, refusedMoment, waitingMoment } from '../shared/motion';
import { el, type PopupEnv } from './kit';
import { note } from './home';

export const UNLOCK_POLL_INTERVAL_MS = 700;
export const UNLOCK_POLL_TIMEOUT_MS = 120_000;

/** Qafl and the add-on are of different ages; what works goes on working under this note. */
export function versionCard(session: SessionState, env: PopupEnv): HTMLElement | null {
  const card = (title: string, body: string) => {
    const element = note('note-warn', 'info', title, body);
    element.classList.add('version-card');
    return element;
  };
  if (session.compatibility === 'desktopTooOld') {
    return card(env.t('versionDesktopTooOldTitle'), env.t('versionDesktopTooOldBody'));
  }
  if (session.compatibility === 'extensionTooOld') {
    return card(env.t('versionExtensionTooOldTitle'), env.t('versionExtensionTooOldBody'));
  }
  return null;
}

export interface StateCallbacks {
  onSession(next: SessionState): Promise<void> | void;
}

/**
 * The door: locked, not running, or not connected yet. One sentence and one button. While the
 * app is being asked, the two pins take turns; they move the same whatever the answer will be.
 * Returns what stops asking.
 */
export function renderState(
  container: HTMLElement, session: SessionState, env: PopupEnv, callbacks: StateCallbacks,
): () => void {
  let disposed = false;
  let asking = false;
  let poll: ReturnType<typeof setInterval> | undefined;
  let deadline: ReturnType<typeof setTimeout> | undefined;

  const kind = session.connection.kind;
  const lock = doorLock(kind === 'unassociated' ? 'open' : 'locked');
  const title = el('h1', 'state-title');
  const body = el('p', 'state-body');
  const message = el('p', 'state-message');
  message.id = 'state-message';
  message.setAttribute('role', 'alert');
  const action = el('button', 'primary state-action');
  action.type = 'button';
  action.id = 'state-action';
  const cancel = el('button', 'ghost', env.t('cancel'));
  cancel.type = 'button';
  cancel.id = 'state-cancel';
  const help = el('button', 'ghost', env.t('setupHelp'));
  help.type = 'button';
  help.id = 'state-help';
  help.addEventListener('click', () => env.openOptions());

  const words = {
    locked: { title: env.t('lockedTitle'), body: env.t('lockedBody'), action: env.t('unlockQafl') },
    disconnected: { title: env.t('notRunningTitle'), body: env.t('notRunningBody'), action: env.t('tryAgain') },
    unassociated: {
      title: env.t('connectBrowserTo', {
        database: (kind === 'unassociated' && session.connection.databaseName) || env.t('desktopName'),
      }),
      body: env.t('connectBody'),
      action: env.t('connect'),
    },
    unlocked: { title: '', body: '', action: '' },
  }[kind];

  const stopAsking = () => {
    clearInterval(poll);
    clearTimeout(deadline);
    poll = undefined;
    deadline = undefined;
    asking = false;
  };
  const rest = (problem = '') => {
    stopAsking();
    title.textContent = words.title;
    body.textContent = words.body;
    action.textContent = words.action;
    message.textContent = problem;
    message.hidden = !problem;
    action.hidden = false;
    cancel.hidden = true;
    help.hidden = kind === 'locked';
    if (problem) refusedMoment(lock);
    else endMotion(lock);
  };
  const wait = () => {
    asking = true;
    title.textContent = env.t('waitingForQafl');
    body.textContent = env.t('waitingBody');
    message.hidden = true;
    action.hidden = true;
    help.hidden = true;
    cancel.hidden = false;
    cancel.focus();
    waitingMoment(lock);
  };
  const accept = (next: SessionState): boolean => {
    if (disposed || !asking) return false;
    if (next.connection.kind === kind) return false;
    // The pins go on taking turns until the vault is drawn; then the door folds.
    stopAsking();
    void callbacks.onSession(next);
    return true;
  };
  cancel.addEventListener('click', () => {
    rest();
    action.focus();
  });

  action.addEventListener('click', () => {
    if (asking || disposed) return;
    wait();
    if (kind === 'locked') {
      let polling = false;
      poll = setInterval(() => {
        if (polling) return;
        polling = true;
        void request('getSession', {}).then(accept).catch(() => {}).finally(() => {
          polling = false;
        });
      }, UNLOCK_POLL_INTERVAL_MS);
      deadline = setTimeout(() => {
        rest(env.t('unlockError'));
        action.focus();
      }, UNLOCK_POLL_TIMEOUT_MS);
      void request('unlock', {}).then(accept).catch(() => {
        if (disposed || !asking) return;
        rest(env.t('unlockError'));
        action.focus();
      });
      return;
    }
    const silent = env.t(kind === 'unassociated' ? 'connectRefused' : 'connectError');
    void env.connect()
      .then(() => {
        if (disposed) return;
        // Still the same door: nobody answered, or the person said no.
        rest(silent);
        action.focus();
      })
      .catch(() => {
        if (disposed) return;
        rest(silent);
        action.focus();
      });
  });

  rest();
  container.replaceChildren(el('div', 'door state-door', doorLattice(), lock,
    el('div', 'state-words', title, body, message), el('div', 'state-actions', action, cancel, help)));
  return () => {
    disposed = true;
    stopAsking();
    endMotion(lock);
  };
}
