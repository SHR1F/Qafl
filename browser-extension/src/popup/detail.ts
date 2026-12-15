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

import { request, type EntrySummary } from '../shared/contract';
import { openableUrl } from '../shared/url';
import {
  countdownRing,
  displayHost,
  el,
  formatCode,
  formatDate,
  icon,
  passwordStrength,
  siteTile,
  strengthLabel,
  wirePopoverMenu,
  type PopupEnv,
} from './kit';

type EntryWithTimestamp = EntrySummary & {
  lastModified?: string;
  updatedAt?: string;
};

const MASKED_PASSWORD = '••••••••••••';

/** Calm empty right-pane placeholder when no item is selected. */
export function renderEmptyDetail(container: HTMLElement, env: PopupEnv): void {
  container.className = 'pane-surface detail-empty-wrap';
  container.replaceChildren(
    el('div', 'detail-empty', el('p', 'detail-empty-text', env.t('selectItemHint'))),
  );
}

/**
 * Renders the right-pane item detail strictly from in-memory EntrySummary data.
 * Secrets are fetched lazily only when needed (eye toggle, copy, OTP, or opening Notes).
 * Returns a cleanup that stops timers and detaches menus.
 */
export function renderDetail(
  container: HTMLElement,
  entry: EntrySummary,
  env: PopupEnv,
): () => void {
  let totpTimer: ReturnType<typeof setInterval> | undefined;
  let disposed = false;
  let remaining = 0;
  let period = 30;
  let revealed = false;
  let revealing = false;

  container.className = 'pane-surface detail-pane pane-fade';
  container.setAttribute('aria-label', entry.title || displayHost(entry.url) || entry.username);

  const safeHref = openableUrl(entry.url);
  const host = displayHost(entry.url);
  const displayTitle = entry.title.trim() || host || entry.username;

  // --- Top row (44 px): group breadcrumb + Autofill outline button + 3-dot menu ---
  const breadcrumbText = entry.group.trim() || entry.database.trim() || env.t('vault');
  const breadcrumb = el('span', 'detail-breadcrumb', breadcrumbText);
  breadcrumb.title = breadcrumbText;

  const fillBtn = el(
    'button',
    'btn-outline detail-fill',
    env.t(env.forThisSite(entry) ? 'autofill' : 'openAndFill'),
  );
  fillBtn.type = 'button';
  fillBtn.addEventListener('click', () => {
    void env.fillEntry(entry, 'login').catch(() => env.toast(env.t('fillError'), true));
  });

  const menuBtn = el('button', 'pane-icon-btn detail-menu-btn');
  menuBtn.type = 'button';
  menuBtn.id = 'detail-menu-btn';
  menuBtn.setAttribute('aria-label', env.t('itemActions'));
  menuBtn.setAttribute('aria-haspopup', 'menu');
  menuBtn.setAttribute('aria-expanded', 'false');
  menuBtn.setAttribute('aria-controls', 'detail-menu');
  menuBtn.title = env.t('itemActions');
  menuBtn.append(icon('more', 16));

  const menuEl = el('div', 'popover-menu');
  menuEl.id = 'detail-menu';
  menuEl.setAttribute('role', 'menu');
  menuEl.hidden = true;

  const menuController = wirePopoverMenu(menuBtn, menuEl, [
    {
      id: 'detail-open-qafl',
      label: env.t('openInQafl'),
      icon: 'external',
      onSelect: () => void env.openInQafl(entry.uuid),
    },
    {
      id: 'detail-copy-website',
      label: env.t('copyWebsite'),
      icon: 'copy',
      disabled: !entry.url.trim(),
      onSelect: () => {
        const target = safeHref ?? entry.url.trim();
        if (target) void env.copyPlainText(target, env.t('websiteCopied'));
      },
    },
    {
      id: 'detail-edit-qafl',
      label: env.t('editInQafl'),
      icon: 'edit',
      onSelect: () => void env.openInQafl(entry.uuid),
    },
  ]);

  const menuAnchor = el('div', 'menu-anchor', menuBtn, menuEl);
  const topBar = el('div', 'detail-top', breadcrumb, el('div', 'detail-top-actions', fillBtn, menuAnchor));

  // --- Title block: 40 px tile + 17 px 600 title + host under it ---
  const heroText = el('div', 'detail-hero-text', el('h2', 'detail-title', displayTitle));
  if (host || entry.expired) {
    const subRow = el('div', 'detail-sub');
    if (host) subRow.append(el('span', 'detail-host tech', host));
    if (entry.expired) subRow.append(el('span', 'expired-label', env.t('expired')));
    heroText.append(subRow);
  }
  const hero = el('div', 'detail-hero', siteTile(entry, 'lg'), heroText);

  // --- Grouped fields card (radius 10, --bg-surface-2, hairlines, no shadows) ---
  const group = el('div', 'detail-group');

  const copyBadge = () => {
    const span = el('span', 'detail-copy-icon', icon('copy', 15));
    span.setAttribute('aria-hidden', 'true');
    return span;
  };

  // 1. Username (from in-memory EntrySummary)
  if (entry.username) {
    const valueEl = el('span', 'detail-value tech', entry.username);
    const btn = el(
      'button',
      'detail-row-action',
      el('span', 'detail-row-content', el('span', 'detail-field-label', env.t('username')), valueEl),
      copyBadge(),
    );
    btn.type = 'button';
    btn.dataset.field = 'username';
    btn.setAttribute('aria-label', `${env.t('username')}: ${entry.username}`);
    btn.addEventListener('click', () => {
      void env.copyField(entry, 'username').catch(() => env.toast(env.t('copyError'), true));
    });
    group.append(el('div', 'detail-row', btn));
  }

  // 2. Password (masked at rest; never in DOM until user clicks eye toggle)
  {
    const valueEl = el('span', 'detail-value detail-password tech', MASKED_PASSWORD);
    const strengthEl = el('span', 'detail-strength');
    strengthEl.hidden = true;

    const copyBtn = el(
      'button',
      'detail-row-action',
      el('span', 'detail-row-content', el('span', 'detail-field-label', env.t('password')), valueEl),
    );
    copyBtn.type = 'button';
    copyBtn.dataset.field = 'password';
    copyBtn.setAttribute('aria-label', env.t('copyFieldAction', { label: env.t('password') }));
    copyBtn.addEventListener('click', () => {
      void env.copyField(entry, 'password').catch(() => env.toast(env.t('copyError'), true));
    });

    const revealBtn = el('button', 'detail-reveal');
    revealBtn.type = 'button';
    revealBtn.setAttribute('aria-label', env.t('revealPassword'));
    revealBtn.setAttribute('aria-pressed', 'false');
    revealBtn.title = env.t('revealPassword');
    revealBtn.append(icon('eye', 16));

    const setMasked = () => {
      revealed = false;
      valueEl.textContent = MASKED_PASSWORD;
      revealBtn.setAttribute('aria-label', env.t('revealPassword'));
      revealBtn.setAttribute('aria-pressed', 'false');
      revealBtn.title = env.t('revealPassword');
      revealBtn.replaceChildren(icon('eye', 16));
    };

    revealBtn.addEventListener('click', event => {
      event.stopPropagation();
      if (revealing || disposed) return;
      if (revealed) {
        setMasked();
        return;
      }
      revealing = true;
      revealBtn.disabled = true;
      void request('secrets', { uuid: entry.uuid, fields: ['password'] })
        .then(secrets => {
          if (disposed) return;
          const secret = secrets.password;
          if (secret === undefined) {
            env.toast(env.t('itemError'), true);
            return;
          }
          revealed = true;
          valueEl.textContent = secret;
          const { level } = passwordStrength(secret);
          strengthEl.dataset.level = level;
          strengthEl.textContent = strengthLabel(level, env.t);
          strengthEl.hidden = false;
          revealBtn.setAttribute('aria-label', env.t('hidePassword'));
          revealBtn.setAttribute('aria-pressed', 'true');
          revealBtn.title = env.t('hidePassword');
          revealBtn.replaceChildren(icon('eyeOff', 16));
        })
        .catch(() => {
          if (!disposed) env.toast(env.t('itemError'), true);
        })
        .finally(() => {
          revealing = false;
          if (!disposed) revealBtn.disabled = false;
        });
    });

    const endControls = el('div', 'detail-row-controls', revealBtn, strengthEl, copyBadge());
    const passwordRow = el('div', 'detail-row detail-row-password', copyBtn, endControls);
    passwordRow.addEventListener('click', event => {
      if ((event.target as HTMLElement | null)?.closest('button')) return;
      void env.copyField(entry, 'password').catch(() => env.toast(env.t('copyError'), true));
    });
    group.append(passwordRow);
  }

  // 3. One-time code (only when entry.hasTotp; fetches ONLY 'totp' lazily)
  let codeValueEl: HTMLElement | undefined;
  let ring: ReturnType<typeof countdownRing> | undefined;

  const paintCode = () => {
    if (!codeValueEl || !ring) return;
    ring.set(remaining, period);
    ring.svg.setAttribute('role', 'img');
    ring.svg.setAttribute('aria-label', env.t('codeRefreshesIn', { seconds: Math.max(0, remaining) }));
  };

  const fetchTotp = () => {
    void request('secrets', { uuid: entry.uuid, fields: ['totp'] })
      .then(secrets => {
        if (disposed || !codeValueEl) return;
        if (secrets.totp !== undefined) {
          codeValueEl.textContent = formatCode(secrets.totp);
          period = secrets.totpPeriod && secrets.totpPeriod > 0 ? secrets.totpPeriod : period;
          remaining = secrets.totpRemaining ?? period;
          paintCode();
        }
      })
      .catch(() => {
        if (!disposed) {
          remaining = period;
          paintCode();
        }
      });
  };

  if (entry.hasTotp) {
    ring = countdownRing(16);
    ring.svg.classList.add('ring-detail');
    codeValueEl = el('span', 'detail-value detail-code tech', '••• •••');
    const codeTrailing = el('span', 'detail-code-end', ring.svg, copyBadge());
    const btn = el(
      'button',
      'detail-row-action',
      el('span', 'detail-row-content', el('span', 'detail-field-label', env.t('oneTimeCode')), codeValueEl),
      codeTrailing,
    );
    btn.type = 'button';
    btn.dataset.field = 'totp';
    btn.setAttribute('aria-label', env.t('copyFieldAction', { label: env.t('oneTimeCode') }));
    btn.addEventListener('click', () => {
      void env.copyField(entry, 'totp').catch(() => env.toast(env.t('copyError'), true));
    });
    group.append(el('div', 'detail-row', btn));
    fetchTotp();

    totpTimer = setInterval(() => {
      if (disposed || !codeValueEl) return;
      if (remaining > 0) remaining -= 1;
      if (remaining <= 0) {
        fetchTotp();
        return;
      }
      paintCode();
    }, 1000);
  }

  // 4. Website (accent link, from in-memory EntrySummary)
  if (safeHref && host) {
    const link = el('a', 'detail-value detail-website tech', host);
    link.href = safeHref;
    link.target = '_blank';
    link.rel = 'noopener noreferrer';
    link.setAttribute('aria-label', env.t('openWebsite', { host }));
    link.addEventListener('click', event => {
      event.stopPropagation();
    });

    const copyWebsiteBtn = el('button', 'detail-row-copy-btn', icon('copy', 15));
    copyWebsiteBtn.type = 'button';
    copyWebsiteBtn.setAttribute('aria-label', env.t('copyWebsite'));
    copyWebsiteBtn.title = env.t('copyWebsite');
    copyWebsiteBtn.addEventListener('click', event => {
      event.stopPropagation();
      void env.copyPlainText(safeHref, env.t('websiteCopied'));
    });

    const row = el(
      'div',
      'detail-row detail-row-website',
      el('div', 'detail-row-content', el('span', 'detail-field-label', env.t('website')), link),
      copyWebsiteBtn,
    );
    row.addEventListener('click', () => {
      void env.copyPlainText(safeHref, env.t('websiteCopied'));
    });
    group.append(row);
  }

  // --- Notes block (collapsed; fetches 'notes' lazily only when expanded, clears DOM when closed) ---
  const notesDetails = el('details', 'detail-notes-box');
  const notesChevron = icon('chevron', 13);
  notesChevron.classList.add('disclosure-chevron', 'mirror');
  const notesSummary = el('summary', 'detail-disclosure-summary', notesChevron, el('span', '', env.t('notes')));
  const notesBody = el('div', 'detail-notes-body');
  notesDetails.append(notesSummary, notesBody);

  let notesLoading = false;
  notesDetails.addEventListener('toggle', () => {
    if (!notesDetails.open) {
      notesBody.replaceChildren();
      return;
    }
    if (notesLoading || disposed) return;
    notesLoading = true;
    notesBody.replaceChildren(el('p', 'detail-notes-empty', env.t('loading')));
    void request('secrets', { uuid: entry.uuid, fields: ['notes'] })
      .then(secrets => {
        if (disposed || !notesDetails.open) return;
        const text = secrets.notes?.trim() ? secrets.notes : '';
        if (!text) {
          notesBody.replaceChildren(el('p', 'detail-notes-empty', env.t('noNotes')));
          return;
        }
        const copyNotes = el(
          'button',
          'detail-notes-copy',
          el('span', 'detail-notes-text', text),
          copyBadge(),
        );
        copyNotes.type = 'button';
        copyNotes.setAttribute('aria-label', env.t('copyFieldAction', { label: env.t('notes') }));
        copyNotes.addEventListener('click', () => {
          void env.copyText(text, 'notes').catch(() => env.toast(env.t('copyError'), true));
        });
        notesBody.replaceChildren(copyNotes);
      })
      .catch(() => {
        if (!disposed && notesDetails.open) {
          notesBody.replaceChildren(el('p', 'detail-notes-empty', env.t('itemError')));
        }
      })
      .finally(() => {
        notesLoading = false;
      });
  });

  // --- Collapsed "Last edited <date>" / metadata line ---
  const metaEntry = entry as EntryWithTimestamp;
  const edited = formatDate(metaEntry.lastModified ?? metaEntry.updatedAt, env.language);
  const metaRows = el('div', 'detail-meta-rows');
  if (entry.database) {
    metaRows.append(el('div', 'detail-meta-row', el('span', 'detail-meta-key', env.t('databaseLabel')), el('span', 'detail-meta-val', entry.database)));
  }
  if (entry.group) {
    metaRows.append(el('div', 'detail-meta-row', el('span', 'detail-meta-key', env.t('groupLabel')), el('span', 'detail-meta-val', entry.group)));
  }
  if (entry.hasPasskey) {
    metaRows.append(el('div', 'detail-meta-row', el('span', 'detail-meta-key', env.t('passkeySaved')), el('span', 'detail-meta-val', '✓')));
  }
  if (entry.expired) {
    metaRows.append(el('div', 'detail-meta-row', el('span', 'detail-meta-key', env.t('expired')), el('span', 'detail-meta-val', '✓')));
  }

  const scrollBody = el('div', 'pane-scroll detail-scroll', hero, group, notesDetails);
  if (edited || metaRows.childElementCount > 0) {
    const metaDetails = el('details', 'detail-meta');
    const metaChevron = icon('chevron', 13);
    metaChevron.classList.add('disclosure-chevron', 'mirror');
    const metaTitle = edited ? env.t('lastEdited', { date: edited }) : env.t('moreDetails');
    const metaSummary = el('summary', 'detail-meta-summary', metaChevron, el('span', '', metaTitle));
    if (edited && metaRows.childElementCount === 0) {
      metaRows.append(el('div', 'detail-meta-row', el('span', 'detail-meta-key', metaTitle), el('span', 'detail-meta-val', edited)));
    }
    metaDetails.append(metaSummary, metaRows);
    scrollBody.append(metaDetails);
  }
  container.replaceChildren(topBar, scrollBody);

  return () => {
    disposed = true;
    if (totpTimer !== undefined) clearInterval(totpTimer);
    menuController.destroy();
  };
}
