import themeCss from '../shared/tokens.css';
import sharedCss from '../shared/ui.css';
import shadowCss from './shadow.css';
import { generatePassword, defaultGenerator } from '../shared/generator';
import type { LoginSummary, SaveDraft, ViewState } from '../shared/messages';
import { appearance, avatar, button, copyText, icon, localizer, node, otpSeconds, passwordPreview, statusDot } from '../shared/ui';
import type { FieldKind } from './formDetector';

interface Callbacks {
  open: () => void;
  unlock: () => void;
  fill: (entry: LoginSummary) => Promise<boolean>;
  generated: (value: string) => boolean;
  save: (draft: SaveDraft) => Promise<void>;
  dismiss: (draft: SaveDraft, never: boolean) => Promise<void>;
}

export class ShadowUi {
  private host = node('div');
  private shadow = this.host.attachShadow({ mode: 'closed' });
  private layer = node('div', 'layer');
  private badge = button('', undefined, 'badge');
  private panel = node('section', 'panel');
  private card = node('section', 'save-card');
  private field?: HTMLInputElement;
  private buttons: HTMLButtonElement[] = [];
  private activations: (() => void)[] = [];
  private selected = -1;
  private popover: { field: HTMLInputElement; kind: FieldKind; entries?: LoginSummary[] } | undefined;
  private generated = '';
  private draft?: SaveDraft;
  private timeout?: ReturnType<typeof setTimeout>;
  private ticker?: ReturnType<typeof setInterval>;
  private passwordInput?: HTMLInputElement;
  private view: ViewState;
  private trayBusy = false;

  constructor(view: ViewState, private readonly callbacks: Callbacks) {
    this.view = view;
    const styles = new CSSStyleSheet();
    // Font files are extension pages only. The page-facing UI uses locally available system fonts.
    styles.replaceSync(themeCss.replace(/@font-face\s*\{[^}]*\}/g, '') + sharedCss + shadowCss);
    this.shadow.adoptedStyleSheets = [styles];
    this.badge.hidden = this.panel.hidden = this.card.hidden = true;
    this.badge.setAttribute('aria-haspopup', 'dialog');
    this.panel.setAttribute('role', 'dialog');
    this.card.setAttribute('role', 'dialog');
    this.layer.append(this.badge, this.panel, this.card);
    this.shadow.append(this.layer);
    document.documentElement.append(this.host);
    this.badge.addEventListener('pointerdown', event => event.preventDefault());
    this.badge.addEventListener('click', event => {
      if (event.isTrusted) this.callbacks.open();
    });
    this.shadow.addEventListener('keydown', event => {
      if (event instanceof KeyboardEvent && this.handleKey(event)) event.stopPropagation();
    });
    this.update(view);
  }

  update(view: ViewState) {
    const changed = this.view.settings.language !== view.settings.language || this.view.connection !== view.connection;
    this.view = view;
    appearance(this.layer, view.settings);
    const t = localizer(view.settings);
    this.badge.setAttribute('aria-label', t('openQafl'));
    this.badge.title = t(view.connection);
    this.badge.replaceChildren(icon('crest', 17), statusDot(view.connection));
    this.panel.setAttribute('aria-label', t('openQafl'));
    if (changed && this.popover) this.renderPanel();
    if (!view.settings.save || view.connection !== 'connected' || view.settings.neverAsk.includes(location.origin)) this.clearDraft();
    this.position();
  }

  anchor(field?: HTMLInputElement) {
    this.field = field;
    if (field !== this.popover?.field) this.close();
    this.position();
  }

  position() {
    if (!this.host.isConnected) document.documentElement.append(this.host);
    const field = this.field;
    const rect = field?.getBoundingClientRect();
    const visible = !!field?.isConnected && !!rect && rect.bottom > 0 && rect.top < innerHeight
      && rect.right > 0 && rect.left < innerWidth && rect.width >= 110 && rect.height >= 22;
    this.badge.hidden = !visible || !this.view.settings.inline;
    if (!visible || !field || !rect) {
      this.close();
      return;
    }
    const computed = getComputedStyle(field);
    const rtlField = computed.direction === 'rtl';
    const edge = Number.parseFloat(rtlField ? computed.paddingLeft : computed.paddingRight) || 0;
    const outside = edge < 28 && (rtlField ? rect.left >= 28 : rect.right <= innerWidth - 28);
    const inset = outside ? -27 : Math.min(10, Math.max(3, edge - 26));
    this.badge.style.left = (rtlField ? rect.left + inset : rect.right - 24 - inset) + 'px';
    this.badge.style.top = (rect.top + (rect.height - 24) / 2) + 'px';
    if (!this.panel.hidden) {
      const width = Math.min(innerWidth - 16, Math.max(272, Math.min(rect.width, 340)));
      const rtlUi = this.view.settings.language === 'ar';
      const left = Math.max(8, Math.min(innerWidth - width - 8, rtlUi ? rect.right - width : rect.left));
      this.panel.style.width = width + 'px';
      this.panel.style.left = left + 'px';
      const height = this.panel.offsetHeight;
      const below = rect.bottom + 4;
      const above = rect.top - height - 4;
      const top = below + height <= innerHeight - 8 ? below
        : above >= 8 ? above : Math.max(8, Math.min(below, innerHeight - height - 8));
      this.panel.style.top = top + 'px';
    }
  }

  owns(event: Event) {
    return event.composedPath().includes(this.host);
  }

  get isOpen() {
    return !!this.popover;
  }

  show(field: HTMLInputElement, kind: FieldKind, entries?: LoginSummary[]) {
    if (this.popover?.field !== field) this.generated = '';
    this.popover = { field, kind, entries };
    this.renderPanel();
  }

  close() {
    this.popover = undefined;
    this.generated = '';
    this.panel.hidden = true;
    this.panel.replaceChildren();
    this.buttons = [];
    this.activations = [];
    this.badge.setAttribute('aria-expanded', 'false');
    clearInterval(this.ticker);
  }

  handleKey(event: KeyboardEvent): boolean {
    if (!event.isTrusted) return false;
    if (event.key === 'Escape' && this.popover) {
      this.close();
      event.preventDefault();
      return true;
    }
    if (!this.popover || !this.buttons.length) return false;
    if (event.key === 'ArrowDown' || event.key === 'ArrowUp') {
      this.selected = this.selected < 0 && event.key === 'ArrowUp' ? this.buttons.length - 1
        : (this.selected + (event.key === 'ArrowDown' ? 1 : -1) + this.buttons.length) % this.buttons.length;
      this.buttons.forEach((item, index) => item.dataset.active = String(index === this.selected));
      this.buttons[this.selected].scrollIntoView({ block: 'nearest' });
      event.preventDefault();
      return true;
    }
    if (event.key === 'Enter' && this.selected >= 0) {
      this.activations[this.selected]?.();
      event.preventDefault();
      return true;
    }
    return false;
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
    this.timeout = setTimeout(() => this.clearDraft(), 60_000);
  }

  clearDraft() {
    clearTimeout(this.timeout);
    if (this.passwordInput) this.passwordInput.value = '';
    this.passwordInput = undefined;
    this.draft = undefined;
    this.card.replaceChildren();
    this.card.hidden = true;
  }

  private async fill(entry: LoginSummary) {
    if (this.trayBusy) return;
    this.trayBusy = true;
    try {
      if (await this.callbacks.fill(entry)) this.close();
      else {
        const footer = this.panel.querySelector('[role="status"]');
        if (footer) footer.textContent = localizer(this.view.settings)('fillError');
      }
    } finally {
      this.trayBusy = false;
    }
  }

  private renderPanel() {
    if (!this.popover) return;
    clearInterval(this.ticker);
    const { field, kind, entries } = this.popover;
    const t = localizer(this.view.settings);
    const close = button(t('dismiss'), 'x', 'ghost icon-button', true);
    close.addEventListener('click', event => { if (event.isTrusted) this.close(); });
    const title = kind === 'new-password' ? t('strongPassword') : location.host;
    this.panel.replaceChildren(node('div', 'panel-header', icon('crest', 20), node('strong', kind === 'new-password' ? '' : 'tech', title), close));
    const footer = node('div', 'panel-footer');
    footer.setAttribute('role', 'status');
    this.selected = -1;
    this.buttons = [];
    this.activations = [];

    if (kind === 'new-password') {
      this.generated ||= generatePassword(defaultGenerator).password;
      const preview = node('div', 'preview', passwordPreview(this.generated));
      const fill = button(t('fill'), 'arrow', 'primary');
      const copy = button(t('copy'), 'copy');
      const refresh = button(t('regenerate'), 'refresh', 'ghost icon-button', true);
      const fillPassword = () => {
        if (this.callbacks.generated(this.generated)) this.close();
        else footer.textContent = t('fillError');
      };
      const copyPassword = async () => {
        try {
          await copyText(this.generated);
          footer.textContent = t('copied');
        } catch {
          footer.textContent = t('error');
        }
      };
      const regenerate = () => {
        this.generated = generatePassword(defaultGenerator).password;
        preview.replaceChildren(passwordPreview(this.generated));
        footer.textContent = '';
      };
      this.buttons.push(fill, copy, refresh);
      this.activations.push(fillPassword, () => { void copyPassword(); }, regenerate);
      this.buttons.forEach((control, index) => control.addEventListener('click', event => {
        if (event.isTrusted) this.activations[index]?.();
      }));
      this.panel.append(node('div', 'panel-body', preview, node('div', 'actions', fill, copy, refresh)));
    } else if (this.view.connection !== 'connected') {
      const status = this.view.connection;
      const hint = status === 'locked' ? 'lockedHint' : status === 'unpaired' ? 'unpairedHint' : 'disconnectedHint';
      const body = node('div', 'panel-body', node('strong', '', t(status)), node('p', '', t(hint)));
      if (status === 'locked') {
        const unlock = button(t('unlock'), 'unlock', 'primary');
        unlock.addEventListener('click', event => { if (event.isTrusted) this.callbacks.unlock(); });
        body.append(unlock);
      }
      this.panel.append(body);
    } else if (!entries?.length) {
      this.panel.append(node('div', 'panel-body', node('p', '', t(entries ? 'unavailable' : 'finding'))));
    } else {
      const otpNodes: HTMLElement[] = [];
      for (const entry of entries) {
        const row = button('', undefined, 'entry');
        row.append(avatar(entry.title), node('span', 'entry-info', node('strong', '', entry.title || entry.username),
          node('small', 'tech', entry.username)));
        if (entry.hasOtp && this.view.settings.otp) {
          const otp = node('span', 'otp tech');
          row.append(otp);
          otpNodes.push(otp);
        }
        row.addEventListener('click', event => { if (event.isTrusted) void this.fill(entry); });
        this.buttons.push(row);
        this.activations.push(() => { void this.fill(entry); });
        this.panel.append(row);
      }
      if (otpNodes.length) {
        const tick = () => {
          const seconds = otpSeconds();
          for (const otp of otpNodes) {
            otp.textContent = '2FA · ' + seconds + 's';
            otp.title = t('otpCountdown', { seconds });
          }
        };
        tick();
        this.ticker = setInterval(tick, 1000);
      }
      footer.textContent = t('keyboard');
    }
    this.panel.append(footer);
    this.panel.hidden = false;
    this.badge.setAttribute('aria-expanded', 'true');
    this.field = field;
    this.position();
  }
}
