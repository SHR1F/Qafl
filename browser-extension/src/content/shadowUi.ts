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

import themeCss from '../shared/tokens.css';
import sharedCss from '../shared/ui.css';
import shadowCss from './shadow.css';
import type { SaveDraft, ViewState } from '../shared/messages';
import { appearance, button, icon, localizer, node, statusDot } from '../shared/ui';
import { fieldsIn, scopeFor, usableOtpBox } from './formDetector';
import type { FieldKind } from './formDetector';
import { authorizeMenuClick } from './visibility';
import type { MenuGate } from './visibility';

export type MenuAction =
  | { token: string; action: 'fill'; uuid: string; isTrusted: boolean }
  | { token: string; action: 'generated'; password: string; isTrusted: boolean };

interface Callbacks {
  open: () => void;
  unlock: () => void;
  fill: (uuid: string) => Promise<boolean>;
  generated: (value: string) => boolean;
  registerMenu: (token: string, kind: FieldKind) => Promise<void>;
  dismissMenu: (token: string) => void;
  save: (draft: SaveDraft) => Promise<void>;
  dismiss: (draft: SaveDraft, never: boolean) => Promise<void>;
}

interface OpenMenu extends MenuGate {
  token: string;
  field: HTMLInputElement;
  kind: FieldKind;
  iframe: HTMLIFrameElement;
  observer?: IntersectionObserver;
  tracked: boolean;
  intersectionVisible?: boolean;
}

function menuToken(): string {
  const bytes = new Uint8Array(16);
  crypto.getRandomValues(bytes);
  return Array.from(bytes, byte => byte.toString(16).padStart(2, '0')).join('');
}

export class ShadowUi {
  private host = node('div');
  private shadow = this.host.attachShadow({ mode: 'closed' });
  private layer = node('div', 'layer');
  private badge = button('', undefined, 'badge');
  private card = node('section', 'save-card');
  private field?: HTMLInputElement;
  private menu?: OpenMenu;
  private draft?: SaveDraft;
  private timeout?: ReturnType<typeof setTimeout>;
  private passwordInput?: HTMLInputElement;
  private view: ViewState;

  constructor(view: ViewState, private readonly callbacks: Callbacks) {
    this.view = view;
    const styles = new CSSStyleSheet();
    // Font files are extension pages only. The page-facing UI uses locally available system fonts.
    styles.replaceSync(themeCss.replace(/@font-face\s*\{[^}]*\}/g, '') + sharedCss + shadowCss);
    this.shadow.adoptedStyleSheets = [styles];
    this.badge.hidden = this.card.hidden = true;
    this.badge.setAttribute('aria-haspopup', 'dialog');
    this.card.setAttribute('role', 'dialog');
    this.layer.append(this.badge, this.card);
    this.shadow.append(this.layer);
    document.documentElement.append(this.host);
    this.badge.addEventListener('pointerdown', event => event.preventDefault());
    // The badge only opens the extension-origin iframe menu. It never fills.
    this.badge.addEventListener('click', event => {
      if (event.isTrusted) this.callbacks.open();
    });
    this.shadow.addEventListener('keydown', event => {
      if (event instanceof KeyboardEvent && this.handleKey(event)) event.stopPropagation();
    });
    this.update(view);
  }

  update(view: ViewState) {
    this.view = view;
    appearance(this.layer, view.settings);
    const t = localizer(view.settings);
    this.badge.setAttribute('aria-label', t('openQafl'));
    this.badge.title = t(view.connection);
    this.badge.replaceChildren(icon('crest', 17), statusDot(view.connection));
    if (!view.settings.save || view.connection !== 'connected' || view.settings.neverAsk.includes(location.origin)) this.clearDraft();
    this.position();
  }

  anchor(field?: HTMLInputElement) {
    this.field = field;
    if (field !== this.menu?.field) this.close();
    this.position();
  }

  position() {
    const field = this.field;
    const rect = field?.getBoundingClientRect();
    // A member of a detected one-time-code group may be far narrower than a
    // normal field. It counts at code-box size (20x20, via usableOtpBox) and
    // the badge anchors to the group's last box so it covers no digit.
    let anchor = field;
    // Group members are single-character boxes; only they need the lookup.
    if (field && rect && field.maxLength === 1) {
      try {
        const group = fieldsIn(scopeFor(field), field).otpGroup;
        if (group?.includes(field) && group.every(box => usableOtpBox(box))) {
          anchor = group[group.length - 1];
        }
      } catch {
        anchor = field;
      }
    }
    const anchorRect = anchor?.getBoundingClientRect();
    const otpSized = anchor !== field && !!anchorRect && anchorRect.width >= 20 && anchorRect.height >= 20;
    const visible = !!field?.isConnected && !!rect && rect.bottom > 0 && rect.top < innerHeight
      && rect.right > 0 && rect.left < innerWidth
      && ((rect.width >= 110 && rect.height >= 22) || otpSized);
    this.badge.hidden = !visible || !this.view.settings.inline;
    if (!visible || !field || !rect || !anchorRect) {
      this.close();
      this.syncHost();
      return;
    }
    const computed = getComputedStyle(anchor ?? field);
    const rtlField = computed.direction === 'rtl';
    const edge = Number.parseFloat(rtlField ? computed.paddingLeft : computed.paddingRight) || 0;
    const outside = edge < 28 && (rtlField ? anchorRect.left >= 28 : anchorRect.right <= innerWidth - 28);
    const inset = outside ? -27 : Math.min(10, Math.max(3, edge - 26));
    this.badge.style.left = (rtlField ? anchorRect.left + inset : anchorRect.right - 24 - inset) + 'px';
    this.badge.style.top = (anchorRect.top + (anchorRect.height - 24) / 2) + 'px';
    if (this.menu) {
      const width = Math.min(innerWidth - 16, Math.max(272, Math.min(rect.width, 340)));
      const height = Math.min(320, innerHeight - 16);
      const rtlUi = this.view.settings.language === 'ar';
      const left = Math.max(8, Math.min(innerWidth - width - 8, rtlUi ? rect.right - width : rect.left));
      const below = rect.bottom + 4;
      const above = rect.top - height - 4;
      const top = below + height <= innerHeight - 8 ? below
        : above >= 8 ? above : Math.max(8, Math.min(below, innerHeight - height - 8));
      const frame = this.menu.iframe;
      frame.style.width = width + 'px';
      frame.style.height = height + 'px';
      frame.style.left = left + 'px';
      frame.style.top = top + 'px';
    }
    this.syncHost();
  }

  /**
   * The shadow host covers the viewport. While nothing is shown it must be
   * detached: in real Chromium its layer makes IntersectionObserver v2
   * report the page (and any subframe below it) as occluded, which would
   * make the menu visibility gate reject every click in a subframe.
   * (Inline display cannot hide it: the :host `all: initial !important`
   * rule wins over inline styles in Chromium, verified in e2e tests.)
   */
  private syncHost() {
    const shown = !this.badge.hidden || !!this.menu || !this.card.hidden;
    if (shown && !this.host.isConnected) document.documentElement.append(this.host);
    else if (!shown && this.host.isConnected) this.host.remove();
  }

  owns(event: Event) {
    return event.composedPath().includes(this.host);
  }

  get isOpen() {
    return !!this.menu;
  }

  async openMenu(field: HTMLInputElement, kind: FieldKind): Promise<boolean> {
    this.close();
    const token = menuToken();
    try {
      await this.callbacks.registerMenu(token, kind);
    } catch {
      return false;
    }
    const iframe = document.createElement('iframe');
    iframe.className = 'menu-frame';
    iframe.title = localizer(this.view.settings)('openQafl');
    iframe.src = chrome.runtime.getURL('menu.html') + '#token=' + token;
    this.layer.append(iframe);
    const menu: OpenMenu = {
      token, field, kind, iframe, visibleAt: Date.now(), intersectionTracked: false, tracked: false,
    };
    this.menu = menu;
    this.trackIntersection(menu);
    this.badge.setAttribute('aria-expanded', 'true');
    this.field = field;
    this.position();
    return true;
  }

  close() {
    const menu = this.menu;
    if (!menu) return;
    this.menu = undefined;
    menu.observer?.disconnect();
    menu.iframe.remove();
    this.badge.setAttribute('aria-expanded', 'false');
    this.callbacks.dismissMenu(menu.token);
    this.syncHost();
  }

  handleKey(event: KeyboardEvent): boolean {
    if (!event.isTrusted) return false;
    if (event.key === 'Escape' && this.menu) {
      this.close();
      event.preventDefault();
      return true;
    }
    return false;
  }

  /** Relayed click from the iframe menu. Honoured only if every gate passes. */
  handleMenuAction(message: MenuAction): boolean {
    const menu = this.menu;
    if (!menu) return false;
    const decision = authorizeMenuClick(
      {
        token: menu.token, visibleAt: menu.visibleAt, iframe: menu.iframe,
        intersectionTracked: menu.tracked, intersectionVisible: menu.intersectionVisible,
      },
      { token: message.token, isTrusted: message.isTrusted },
    );
    if (!decision.allowed) {
      if (decision.closeMenu) this.close();
      return false;
    }
    if (message.action === 'fill') void this.fillSelected(message.uuid);
    else if (message.action === 'generated') this.fillGenerated(message.password);
    return true;
  }

  handleMenuControl(token: string, control: 'dismiss' | 'unlock') {
    if (!this.menu || token !== this.menu.token) return;
    if (control === 'dismiss') this.close();
    else this.callbacks.unlock();
  }

  private async fillSelected(uuid: string) {
    let filled = false;
    try {
      filled = await this.callbacks.fill(uuid);
    } catch {
      filled = false;
    }
    this.close();
    void filled;
  }

  private fillGenerated(password: string) {
    this.callbacks.generated(password);
    this.close();
  }

  private trackIntersection(menu: OpenMenu) {
    if (typeof IntersectionObserver === 'undefined') return;
    const report = (entries: IntersectionObserverEntry[]) => {
      for (const entry of entries) {
        if (entry.target === menu.iframe) {
          menu.intersectionVisible = (entry as IntersectionObserverEntry & { isVisible?: boolean }).isVisible
            ?? entry.isIntersecting;
        }
      }
    };
    try {
      const options = { threshold: [0, 0.5, 1], trackVisibility: true, delay: 100 } as Record<string, unknown>;
      menu.observer = new IntersectionObserver(report, options as IntersectionObserverInit);
      menu.tracked = true;
    } catch {
      try {
        menu.observer = new IntersectionObserver(report, { threshold: [0, 0.5, 1] });
      } catch {
        menu.observer = undefined;
      }
    }
    menu.observer?.observe(menu.iframe);
  }

  showDraft(draft: SaveDraft) {
    if (this.draft?.token === draft.token) return;
    this.clearDraft();
    this.draft = draft;
    const t = localizer(this.view.settings);
    const title = node('input');
    const username = node('input', 'tech');
    const password = node('input', 'tech');
    this.passwordInput = password;
    title.value = draft.title;
    username.value = draft.username;
    password.type = 'password';
    password.value = draft.password;
    for (const input of [title, username, password]) {
      input.autocomplete = 'off';
      input.spellcheck = false;
    }
    const reveal = button(t('reveal'), 'eye', 'ghost icon-button', true);
    reveal.addEventListener('click', event => {
      if (!event.isTrusted) return;
      const visible = password.type === 'password';
      password.type = visible ? 'text' : 'password';
      reveal.title = t(visible ? 'hide' : 'reveal');
      reveal.setAttribute('aria-label', reveal.title);
      reveal.replaceChildren(icon(visible ? 'eyeOff' : 'eye'));
    });
    const heading = node('strong');
    const save = button('', undefined, 'primary');
    const dismiss = button(t('dismiss'), undefined, 'ghost');
    const never = button(t('never'), undefined, 'ghost never');
    const notice = node('p', 'notice');
    notice.setAttribute('role', 'status');
    const editNotice = node('p', 'notice', t('editInDesktop'));
    editNotice.hidden = true;
    title.addEventListener('input', () => { editNotice.hidden = title.value === draft.title; });
    const updateTitle = () => {
      const text = t(draft.updateUsername === username.value ? 'update' : 'save');
      save.textContent = heading.textContent = text;
      this.card.setAttribute('aria-label', text);
    };
    updateTitle();
    username.addEventListener('input', updateTitle);
    for (const [control, action] of [
      [save, () => this.callbacks.save({ ...draft, title: title.value, username: username.value, password: password.value })],
      [dismiss, () => this.callbacks.dismiss(draft, false)],
      [never, () => this.callbacks.dismiss(draft, true)],
    ] as const) {
      control.addEventListener('click', async event => {
        if (!event.isTrusted || save.disabled) return;
        save.disabled = dismiss.disabled = never.disabled = true;
        try {
          await action();
          this.clearDraft();
        } catch {
          notice.textContent = t('error');
          notice.classList.add('error');
          save.disabled = dismiss.disabled = never.disabled = false;
        }
      });
    }
    this.card.replaceChildren(
      node('div', 'save-header', icon('crest', 22), heading),
      node('label', '', t('loginTitle'), title), editNotice,
      node('label', '', t('username'), username),
      node('label', '', t('password'), node('span', 'secret-row', password, reveal)),
      node('div', 'actions', save, dismiss), never, notice,
    );
    this.card.hidden = false;
    this.syncHost();
    this.timeout = setTimeout(() => this.clearDraft(), 60_000);
  }

  clearDraft() {
    clearTimeout(this.timeout);
    if (this.passwordInput) this.passwordInput.value = '';
    this.passwordInput = undefined;
    this.draft = undefined;
    this.card.replaceChildren();
    this.card.hidden = true;
    this.syncHost();
  }
}
