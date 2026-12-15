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

import { request, type EntrySecrets, type EntrySummary } from '../shared/contract';
import { openableUrl } from '../shared/url';
import { countdownRing, domainOf, el, formatCode, icon, tile, type PopupEnv } from './kit';

/** Renders the detail view; returns a cleanup that stops its timers. */
export function renderDetail(
  container: HTMLElement,
  entry: EntrySummary,
  env: PopupEnv,
): () => void {
  let timer: ReturnType<typeof setInterval> | undefined;
  let disposed = false;
  let remaining = 0;
  let period = 30;
  let revealed = false;

  const safeHref = openableUrl(entry.url);
  const domain = safeHref ? domainOf(safeHref) : '';
  const back = el('button', 'detail-back ghost icon-button');
  back.type = 'button';
  back.setAttribute('aria-label', env.t('back'));
  back.title = env.t('back');
  back.append(icon('back', 18));
  back.addEventListener('click', () => env.closeDetail());

  const heading = el('div', 'detail-heading-text', el('h2', 'detail-title', entry.title || entry.username));
  if (domain && safeHref) {
    const link = el('a', 'detail-domain tech', domain);
    link.href = safeHref;
    link.target = '_blank';
    link.rel = 'noopener noreferrer';
    heading.append(link);
  }
  if (entry.expired) heading.append(el('span', 'expired-label', env.t('expired')));

  const header = el('div', 'detail-header', back, tile(entry.title || entry.username, true), heading);
  const fields = el('div', 'detail-fields');
  const status = el('p', 'detail-status', env.t('loading'));
  container.replaceChildren(header, fields, status);
  back.focus();

  const fill = el('button', 'primary detail-fill', env.t(env.forThisSite(entry) ? 'fill' : 'openAndFill'));
  fill.type = 'button';
  fill.addEventListener('click', () => void env.fillEntry(entry, 'login').catch(() => env.toast(env.t('fillError'), true)));
  const actions = el('div', 'detail-actions', fill);
  if (env.supportsShowEntry) {
    const open = el('button', 'ghost detail-open', env.t('openInQafl'));
    open.type = 'button';
    open.addEventListener('click', async () => {
      try {
        await request('openInQafl', { uuid: entry.uuid });
      } catch {
        env.toast(env.t('error'), true);
      }
    });
    actions.append(open);
  }

  const ring = countdownRing(34);
  ring.svg.classList.add('ring-detail');

  let codeValue: HTMLElement | undefined;
  const paintCode = () => {
    if (!codeValue) return;
    ring.set(remaining, period);
    ring.svg.setAttribute('role', 'img');
    ring.svg.setAttribute('aria-label', env.t('codeRefreshesIn', { seconds: Math.max(0, remaining) }));
  };

  const copyRow = (label: string, valueEl: HTMLElement, onCopy: () => Promise<void>) => {
    const copy = el('button', 'detail-field-copy');
    copy.type = 'button';
    copy.setAttribute('aria-label', `${label}: ${valueEl.textContent ?? ''}`);
    copy.append(el('span', 'detail-field-label', label), valueEl);
    copy.addEventListener('click', () => {
      void onCopy().catch(() => env.toast(env.t('copyError'), true));
    });
    return el('div', 'detail-field', copy);
  };

  const applySecrets = (secrets: EntrySecrets) => {
    if (disposed) return;
    status.hidden = true;
    fields.replaceChildren();

    if (secrets.username !== undefined || entry.username) {
      const value = el('span', 'detail-value tech', secrets.username ?? entry.username);
      fields.append(copyRow(env.t('username'), value, () => env.copyField(entry, 'username')));
    }

    if (secrets.password !== undefined) {
      const passwordValue = secrets.password;
      const masked = '••••••••••';
      const value = el('span', 'detail-value tech detail-password', revealed ? passwordValue : masked);
      const reveal = el('button', 'ghost icon-button detail-reveal');
      reveal.type = 'button';
      reveal.setAttribute('aria-label', env.t(revealed ? 'hidePassword' : 'revealPassword'));
      reveal.setAttribute('aria-pressed', String(revealed));
      reveal.title = env.t(revealed ? 'hidePassword' : 'revealPassword');
      reveal.append(icon(revealed ? 'eyeOff' : 'eye', 17));
      reveal.addEventListener('click', event => {
        event.stopPropagation();
        revealed = !revealed;
        value.textContent = revealed ? passwordValue : masked;
        reveal.setAttribute('aria-label', env.t(revealed ? 'hidePassword' : 'revealPassword'));
        reveal.setAttribute('aria-pressed', String(revealed));
        reveal.replaceChildren(icon(revealed ? 'eyeOff' : 'eye', 17));
      });
      const row = copyRow(env.t('password'), value, () => env.copyField(entry, 'password'));
      row.append(reveal);
      fields.append(row);
    }

    if (secrets.totp !== undefined) {
      period = secrets.totpPeriod && secrets.totpPeriod > 0 ? secrets.totpPeriod : 30;
      remaining = secrets.totpRemaining ?? period;
      codeValue = el('span', 'detail-value detail-code tech', formatCode(secrets.totp));
      const codeRow = copyRow(env.t('oneTimeCode'), codeValue, () => env.copyField(entry, 'totp'));
      codeRow.querySelector('.detail-field-copy')?.append(ring.svg);
      fields.append(codeRow);
      paintCode();
    }

    if (secrets.notes) {
      const value = el('span', 'detail-value detail-notes', secrets.notes);
      const details = el('details', 'detail-notes-box');
      const summary = el('summary', '', env.t('notes'));
      const copyNotes = el('button', 'detail-field detail-notes-copy');
      copyNotes.type = 'button';
      copyNotes.setAttribute('aria-label', env.t('notes'));
      copyNotes.append(value);
      copyNotes.addEventListener('click', () => {
        void env.copyText(secrets.notes ?? '', 'notes').catch(() => env.toast(env.t('copyError'), true));
      });
      details.append(summary, copyNotes);
      fields.append(details);
    }

    fields.append(actions);
  };

  void request('secrets', { uuid: entry.uuid, fields: ['username', 'password', 'totp', 'notes'] })
    .then(applySecrets)
    .catch(() => {
      if (!disposed) {
        status.textContent = env.t('itemError');
      }
    });

  timer = setInterval(() => {
    if (disposed || !codeValue) return;
    remaining -= 1;
    if (remaining <= 0) {
      void request('secrets', { uuid: entry.uuid, fields: ['totp'] })
        .then(secrets => {
          if (disposed) return;
          if (secrets.totp !== undefined && codeValue) {
            codeValue.textContent = formatCode(secrets.totp);
            period = secrets.totpPeriod && secrets.totpPeriod > 0 ? secrets.totpPeriod : period;
          }
          remaining = secrets.totpRemaining ?? period;
          paintCode();
        })
        .catch(() => {
          remaining = period;
          paintCode();
        });
      return;
    }
    paintCode();
  }, 1000);

  return () => {
    disposed = true;
    if (timer) clearInterval(timer);
  };
}
