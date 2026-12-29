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
import { el, mark, type PopupEnv } from './kit';

export const UNLOCK_POLL_INTERVAL_MS = 700;
export const UNLOCK_POLL_TIMEOUT_MS = 120_000;

/** Slim version-mismatch notice strip; null when compatible or unknown. */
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

export interface StateCallbacks {
  onSession(next: SessionState): Promise<void> | void;
}

function spinner(): HTMLSpanElement {
  const span = el('span', 'spinner');
  span.setAttribute('aria-hidden', 'true');
  return span;
}

/**
 * Renders full-popup centered states (locked, not running, unassociated).
 * Returns a cleanup callback that cancels any active unlock polling.
 */
export function renderState(
  container: HTMLElement,
  session: SessionState,
  env: PopupEnv,
  callbacks: StateCallbacks,
): () => void {
  let disposed = false;
  let pollTimer: ReturnType<typeof setInterval> | undefined;
  let deadlineTimer: ReturnType<typeof setTimeout> | undefined;
  let pollInFlight = false;

  const stopPolling = () => {
    if (pollTimer !== undefined) {
      clearInterval(pollTimer);
      pollTimer = undefined;
    }
    if (deadlineTimer !== undefined) {
      clearTimeout(deadlineTimer);
      deadlineTimer = undefined;
    }
    pollInFlight = false;
  };

  container.replaceChildren();

  if (session.connection.kind === 'locked') {
    const logo = el('div', 'state-mark', mark(56, 'locked'));
    const title = el('h1', 'state-title', env.t('lockedTitle'));
    const body = el('p', 'state-body', env.t('lockedBody'));
    const action = el('button', 'primary state-action', env.t('unlockQafl'));
    action.type = 'button';
    action.id = 'state-action';

    let waiting = false;
    const resetButton = () => {
      waiting = false;
      action.disabled = false;
      action.removeAttribute('aria-busy');
      action.replaceChildren(env.t('unlockQafl'));
    };

    const acceptSession = (next: SessionState): boolean => {
      if (disposed) return true;
      if (next.connection.kind !== 'locked') {
        stopPolling();
        waiting = false;
        void callbacks.onSession(next);
        return true;
      }
      return false;
    };

    action.addEventListener('click', () => {
      if (waiting || disposed) return;
      waiting = true;
      action.disabled = true;
      action.setAttribute('aria-busy', 'true');
      action.replaceChildren(spinner(), el('span', '', env.t('waitingForQafl')));

      pollTimer = setInterval(() => {
        if (disposed || !waiting || pollInFlight) return;
        pollInFlight = true;
        void request('getSession', {})
          .then(next => {
            pollInFlight = false;
            acceptSession(next);
          })
          .catch(() => {
            pollInFlight = false;
          });
      }, UNLOCK_POLL_INTERVAL_MS);

      deadlineTimer = setTimeout(() => {
        if (disposed || !waiting) return;
        stopPolling();
        resetButton();
        env.toast(env.t('unlockError'), true);
      }, UNLOCK_POLL_TIMEOUT_MS);

      void request('unlock', {})
        .then(next => {
          acceptSession(next);
        })
        .catch(() => {
          if (disposed || !waiting) return;
          stopPolling();
          resetButton();
          env.toast(env.t('unlockError'), true);
        });
    });

    container.append(el('div', 'state-column', logo, title, body, action));
    return () => {
      disposed = true;
      stopPolling();
    };
  }

  if (session.connection.kind === 'disconnected') {
    const logo = el('div', 'state-mark state-mark-muted', mark(56));
    const title = el('h1', 'state-title', env.t('notRunningTitle'));
    const body = el('p', 'state-body', env.t('notRunningBody'));
    const action = el('button', 'primary state-action', env.t('tryAgain'));
    action.type = 'button';
    action.id = 'state-action';

    let busy = false;
    action.addEventListener('click', () => {
      if (busy || disposed) return;
      busy = true;
      action.disabled = true;
      action.setAttribute('aria-busy', 'true');
      void env.connect()
        .catch(() => {
          if (!disposed) env.toast(env.t('connectError'), true);
        })
        .finally(() => {
          if (!disposed) {
            busy = false;
            action.disabled = false;
            action.removeAttribute('aria-busy');
          }
        });
    });

    const help = el('button', 'state-link', env.t('setupHelp'));
    help.type = 'button';
    help.id = 'state-help';
    help.addEventListener('click', () => env.openOptions());

    container.append(el('div', 'state-column', logo, title, body, action, help));
    return () => {
      disposed = true;
      stopPolling();
    };
  }

  if (session.connection.kind === 'unassociated') {
    const database = session.connection.databaseName ?? env.t('desktopName');
    const logo = el('div', 'state-mark', mark(56));
    const title = el('h1', 'state-title', env.t('connectBrowserTo', { database }));
    const body = el('p', 'state-body', env.t('connectBody'));
    const action = el('button', 'primary state-action', env.t('connect'));
    action.type = 'button';
    action.id = 'state-action';

    let busy = false;
    action.addEventListener('click', () => {
      if (busy || disposed) return;
      busy = true;
      action.disabled = true;
      action.setAttribute('aria-busy', 'true');
      void env.connect()
        .catch(() => {
          if (!disposed) env.toast(env.t('connectError'), true);
        })
        .finally(() => {
          if (!disposed) {
            busy = false;
            action.disabled = false;
            action.removeAttribute('aria-busy');
          }
        });
    });

    const help = el('button', 'state-link', env.t('setupHelp'));
    help.type = 'button';
    help.id = 'state-help';
    help.addEventListener('click', () => env.openOptions());

    container.append(el('div', 'state-column', logo, title, body, action, help));
  }

  return () => {
    disposed = true;
    stopPolling();
  };
}
