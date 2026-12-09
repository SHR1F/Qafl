import { defaults, request, siteUrl } from '../shared/messages';
import type { FrameMessage, Listing, SaveDraft, ViewState } from '../shared/messages';
import { darkScheme } from '../shared/ui';
import { LoginOutcomeTracker, captureErrorSnapshot } from './detect/submitOutcome';
import { fieldsIn, fillOtpGroup, fillValue, formKind, safeFormDestination, scopeFor, usable, usableOtpBox } from './formDetector';
import { startPasskeyRelay } from './passkeyRelay';
import { ShadowUi } from './shadowUi';
import type { MenuAction } from './shadowUi';

interface FillData {
  username?: string;
  password?: string;
  otp?: string;
  autoSubmit?: boolean;
}

const ancestorOrigins = Array.from(location.ancestorOrigins ?? []);
const sameOriginFrame = ancestorOrigins.every(origin => origin === location.origin);
/**
 * Cross-origin frame: allowed only on a real https: origin. An opaque
 * origin ('null', e.g. a sandboxed frame) and any ancestor without a real
 * site origin are refused; data:/blob:/about: frames never pass siteUrl()
 * (and the manifest does not inject there in the first place).
 */
const crossOriginFrame = !sameOriginFrame && location.protocol === 'https:'
  && location.origin.startsWith('https://')
  && ancestorOrigins.length > 0 && ancestorOrigins.every(origin => !!siteUrl(origin));
const trustedFrame = !!siteUrl(location.href) && location.origin !== 'null'
  && window.origin === location.origin && (sameOriginFrame || crossOriginFrame);

if (trustedFrame) start();

function start() {
  let view: ViewState = { connection: 'disconnected', settings: defaults, vaultName: '', id: '' };
  let field: HTMLInputElement | undefined;
  let fieldVersion = 0;
  let securityVersion = 0;
  let lastUsername: { value: string; until: number } | undefined;
  let userGesture: { scope: ParentNode; until: number } | undefined;
  let autoSubmitting = false;
  let warmedUrl = '';
  let pendingSubmission: { scope: ParentNode; until: number } | undefined;
  let pendingOutcome: LoginOutcomeTracker | undefined;
  let pendingDraftCheck: ReturnType<typeof setTimeout> | undefined;
  const fieldResize = new ResizeObserver(() => ui.position());

  const ui = new ShadowUi(view, {
    open: () => { if (ui.isOpen) ui.close(); else void openMenu(); },
    unlock: () => {
      void request<ViewState>({ type: 'unlock' }).then(state => {
        update(state);
        if (ui.isOpen) void openMenu();
      }).catch(() => {});
    },
    fill: uuid => fillLogin(uuid),
    generated: fillGenerated,
    registerMenu: async (token, kind) => {
      await request<boolean>({ type: 'menuOpen', token, kind });
    },
    dismissMenu: token => {
      void request({ type: 'menuDismiss', token }).catch(() => {});
    },
    save: async draft => {
      if (await request<boolean>({ ...draft, type: 'save' }) !== true) throw new Error('Save expired');
    },
    dismiss: async (draft, never) => {
      await request({ type: never ? 'never' : 'dismiss', token: draft.token });
    },
  });

  if (window === window.top) startPasskeyRelay();

  function update(state: ViewState) {
    const changed = view.connection !== state.connection || view.id !== state.id;
    if (changed || view.settings.otp !== state.settings.otp) securityVersion++;
    if (changed) {
      warmedUrl = '';
      if (state.connection !== 'connected') {
        lastUsername = undefined;
        pendingOutcome?.cancel();
        pendingOutcome = undefined;
        if (view.connection === 'connected') ui.close();
      }
    }
    view = state;
    ui.update(view);
    if (changed && view.connection === 'connected') {
      scheduleWarm();
      checkDraft();
    }
  }

  /** The detected split-code group containing this input, rechecked now. */
  function groupedOtpGroup(input: HTMLInputElement) {
    const group = fieldsIn(scopeFor(input), input).otpGroup;
    return group?.includes(input) && group.every(box => usableOtpBox(box)) ? group : undefined;
  }

  /** usable(), plus group members: small code boxes count only inside their group. */
  function usableField(input: HTMLInputElement) {
    return usable(input) || (!!groupedOtpGroup(input) && usableOtpBox(input));
  }

  async function openMenu() {
    const input = field;
    if (!input) return;
    const kind = formKind(input);
    if (!kind || (kind === 'otp' && !view.settings.otp)) return;
    // Warm the listing while the iframe loads; the menu itself fetches its
    // own copy from the service worker keyed by the menu token.
    void request<Listing>({ type: 'matches' }).then(result => update(result.state)).catch(() => {});
    if (!usableField(input)) return;
    await ui.openMenu(input, kind);
  }

  function handleMenuMessage(message: FrameMessage): boolean {
    if (message.type === 'menuSelect') {
      return ui.handleMenuAction({
        token: message.token, action: 'fill', uuid: message.uuid,
        isTrusted: message.isTrusted,
      } satisfies MenuAction);
    }
    if (message.type === 'menuGenerated') {
      return ui.handleMenuAction({
        token: message.token, action: 'generated', password: message.password,
        isTrusted: message.isTrusted,
      } satisfies MenuAction);
    }
    if (message.type === 'menuControl') {
      ui.handleMenuControl(message.token, message.control);
      return true;
    }
    return false;
  }

  function setField(input?: HTMLInputElement) {
    if (input === field) return;
    fieldResize.disconnect();
    field = input;
    fieldVersion++;
    ui.anchor(field);
    if (field) fieldResize.observe(field);
  }

  function currentTarget(generated: boolean) {
    const candidate = deepActiveInput();
    if (candidate && formKind(candidate) && usableField(candidate)) return candidate;
    if (field && usableField(field) && formKind(field)) return field;
    const inputs = [...document.querySelectorAll('input')];
    if (generated) {
      const candidates = inputs.filter(input => formKind(input) === 'new-password');
      const groups = new Set(candidates.map(scopeFor));
      if (groups.size === 1) return candidates[0];
      if (groups.size > 1) return;
    }
    const primary = inputs.filter(input => formKind(input) === 'password');
    if (primary.length === 1) return primary[0];
    if (primary.length > 1) return;
    const remaining = inputs.filter(input => ['username', 'otp'].includes(formKind(input) ?? ''));
    if (!generated && remaining.length === 1) return remaining[0];
  }

  async function fillLogin(uuid: string) {
    const input = currentTarget(false);
    if (!input || !safeFormDestination(input)) return false;
    const kind = formKind(input);
    if (!kind || kind === 'new-password' || kind === 'otp' && !view.settings.otp) return false;
    const version = fieldVersion;
    const security = securityVersion;
    const url = location.href;
    const scope = scopeFor(input);
    const valid = () => version === fieldVersion && security === securityVersion && location.href === url
      && document.visibilityState !== 'hidden' && scopeFor(input) === scope && usableField(input) && safeFormDestination(input);
    try {
      const reply = await request<FillData>({ type: 'fill', uuid, kind: kind === 'otp' ? 'otp' : 'login' });
      if (!valid() || formKind(input) !== kind) return false;
      if (kind === 'otp') {
        if (!reply.otp || !view.settings.otp) return false;
        const group = groupedOtpGroup(input);
        return group ? fillOtpGroup(group, reply.otp) : fillValue(input, reply.otp);
      }
      const fields = fieldsIn(scope, input);
      let filled = false;
      if (reply.username !== undefined && fields.username && safeFormDestination(fields.username)) {
        filled = fillValue(fields.username, reply.username);
        if (filled) rememberUsername(reply.username);
      }
      const password = fieldsIn(scope, input).password;
      let filledPassword = false;
      if (valid() && password && reply.password && safeFormDestination(password)) {
        filledPassword = fillValue(password, reply.password);
      }
      if (filledPassword && valid() && reply.autoSubmit && view.settings.autoSubmit && !crossOriginFrame && password?.form
        && password.form === input.form && password.form.method.toLowerCase() === 'post'
        && !fields.newPasswords.length && !fields.otp) {
        const form = password.form;
        autoSubmitting = true;
        try { HTMLFormElement.prototype.requestSubmit.call(form); }
        finally { autoSubmitting = false; }
      }
      return filled || filledPassword;
    } catch {
      return false;
    }
  }

  function fillGenerated(value: string) {
    const input = currentTarget(true);
    if (!input || !safeFormDestination(input)) return false;
    const scope = scopeFor(input);
    const fields = fieldsIn(scope, input);
    const targets = fields.newPasswords.length ? fields.newPasswords
      : (fields.password ? [fields.password] : []);
    let filled = false;
    for (const target of targets) {
      if (scopeFor(input) !== scope || !usable(input) || scopeFor(target) !== scope || !safeFormDestination(target)) break;
      filled = fillValue(target, value) || filled;
    }
    return filled;
  }

  function rememberUsername(value: string) {
    if (value) lastUsername = { value, until: Date.now() + 120_000 };
  }

  function capture(scope: ParentNode, anchor?: HTMLInputElement) {
    if (!view.settings.save || view.connection !== 'connected' || view.settings.neverAsk.includes(location.origin)) return;
    const inputs = fieldsIn(scope, anchor);
    const username = inputs.username?.value || (lastUsername && lastUsername.until > Date.now() ? lastUsername.value : '');
    if (inputs.username?.value) rememberUsername(inputs.username.value);
    const input = inputs.newPasswords[0] ?? inputs.password;
    if (!input && inputs.username?.value && !inputs.otp && safeFormDestination(inputs.username)) {
      void request({ type: 'rememberStep', username: inputs.username.value }).catch(() => {});
    }
    if (!input || !input.value || !safeFormDestination(input)
      || inputs.newPasswords.some(candidate => candidate.value && candidate.value !== input.value)) return;
    if (pendingSubmission?.scope === scope && pendingSubmission.until > Date.now()) return;
    pendingSubmission = { scope, until: Date.now() + 700 };
    const version = securityVersion;
    // Snapshot errors synchronously, before the page's own submit handler
    // runs. The draft is still created exactly as before, but the prompt is
    // held by the tracker until the login shows a success signal (form or
    // password removed/hidden, no new error) within 5 s; a navigation needs
    // no signal here because the next page asks for the draft itself.
    pendingOutcome?.cancel();
    const loginFields = [inputs.username, inputs.password, ...inputs.newPasswords, inputs.otp]
      .filter((candidate): candidate is HTMLInputElement => !!candidate);
    const outcome = new LoginOutcomeTracker({
      root: document, scope, password: input, fields: loginFields,
      snapshot: captureErrorSnapshot(document, loginFields),
      canShow: () => securityVersion === version && view.settings.save
        && view.connection === 'connected' && !view.settings.neverAsk.includes(location.origin),
      show: draft => {
        if (pendingOutcome === outcome) pendingOutcome = undefined;
        ui.showDraft(draft);
      },
      dismiss: draft => {
        if (pendingOutcome === outcome) pendingOutcome = undefined;
        void request({ type: 'dismiss', token: draft.token }).catch(() => {});
      },
    });
    pendingOutcome = outcome;
    outcome.begin();
    void request<SaveDraft | null>({ type: 'submit', username, password: input.value })
      .then(draft => {
        if (draft) outcome.setDraft(draft);
        else {
          outcome.cancel();
          if (pendingOutcome === outcome) pendingOutcome = undefined;
        }
      })
      .catch(() => {
        outcome.cancel();
        if (pendingOutcome === outcome) pendingOutcome = undefined;
      });
  }

  function checkDraft() {
    clearTimeout(pendingDraftCheck);
    // A submit in this document is still being judged: the tracker shows or
    // drops its draft. After a navigation this is a fresh document with no
    // tracker, so the held draft is offered here as before.
    if (pendingOutcome) return;
    if (!view.settings.save || view.connection !== 'connected' || view.settings.neverAsk.includes(location.origin)) return;
    const version = securityVersion;
    void request<SaveDraft | null>({ type: 'draft' }).then(draft => {
      if (draft && version === securityVersion && view.settings.save) ui.showDraft(draft);
    }).catch(() => {});
  }

  function deepActiveInput() {
    let active = document.activeElement;
    while (active?.shadowRoot?.activeElement) active = active.shadowRoot.activeElement;
    return active instanceof HTMLInputElement ? active : undefined;
  }

  function inputFrom(event: Event) {
    return event.composedPath().find(node => node instanceof HTMLInputElement);
  }

  document.addEventListener('focusin', event => {
    if (!event.isTrusted || ui.owns(event)) return;
    const input = inputFrom(event);
    const kind = input && formKind(input);
    setField(kind && (kind !== 'otp' || view.settings.otp) ? input : undefined);
    if (field) scheduleWarm();
  }, true);
  document.addEventListener('focusout', event => {
    if (!event.isTrusted || ui.owns(event)) return;
    queueMicrotask(() => {
      if (!ui.isOpen && !deepActiveInput()) ui.anchor(undefined);
    });
  }, true);
  document.addEventListener('pointerdown', event => {
    if (!event.isTrusted || ui.owns(event)) return;
    if (event.composedPath()[0] !== field) ui.close();
  }, true);
  document.addEventListener('input', event => {
    if (!event.isTrusted || ui.owns(event)) return;
    const input = inputFrom(event);
    if (input && formKind(input) === 'username') rememberUsername(input.value);
  }, true);

  document.addEventListener('keydown', event => {
    if (!event.isTrusted || ui.owns(event)) return;
    if (ui.handleKey(event)) {
      event.stopPropagation();
      return;
    }
    const input = inputFrom(event);
    if (!input) return;
    if (event.key === 'ArrowDown' && event.altKey && input === field) {
      event.preventDefault();
      void openMenu();
    }
    if (event.key === 'Enter' && formKind(input)) {
      const scope = scopeFor(input);
      userGesture = { scope, until: Date.now() + 1500 };
      // Form-less SPA sign-ins can be submitted from their keyboard handler.
      if (!input.form) capture(scope, input);
    }
  }, true);

  document.addEventListener('click', event => {
    if (!event.isTrusted || ui.owns(event)) return;
    const control = event.composedPath().find(node => node instanceof HTMLElement
      && node.matches('button, input[type="submit"], [role="button"]')) as HTMLElement | undefined;
    if (!control) return;
    const form = control instanceof HTMLButtonElement || control instanceof HTMLInputElement ? control.form : null;
    const submit = control instanceof HTMLButtonElement && control.type === 'submit' || control instanceof HTMLInputElement;
    const text = [control.textContent, control.getAttribute('aria-label')].join(' ').trim();
    const spaButton = /^(?:sign\s*in|log\s*in|sign\s*up|register|continue|next|submit|save password|change password|create account|دخول|تسجيل الدخول|متابعة|التالي|حفظ كلمة المرور)$/i.test(text);
    if (!submit && !spaButton) return;
    const root = control.getRootNode();
    const scope = form ?? control.closest('[role="form"], fieldset') ?? (root as ParentNode);
    userGesture = { scope, until: Date.now() + 1500 };
    if (spaButton && (!form || !submit)) capture(scope, field);
    if (form && submit && (!form.matches(':invalid') || form.noValidate
      || (control instanceof HTMLButtonElement || control instanceof HTMLInputElement) && control.formNoValidate)) {
      // Snapshot before a SPA can clear the form in its submit handler.
      capture(scope, field);
    }
  }, true);

  document.addEventListener('submit', event => {
    if (event.isTrusted && !autoSubmitting && event.target instanceof HTMLFormElement && userGesture?.scope === event.target
      && userGesture.until >= Date.now()) capture(event.target, field);
  }, true);

  chrome.runtime.onMessage.addListener((message: FrameMessage, sender, respond) => {
    if (sender.id !== chrome.runtime.id || sender.tab || !message) return;
    if (message.type === 'stateChanged') {
      update(message.state);
      return;
    }
    if (message.type === 'draftAvailable') {
      checkDraft();
      return;
    }
    if (message.type === 'menuSelect' || message.type === 'menuGenerated' || message.type === 'menuControl') {
      respond(handleMenuMessage(message));
      return;
    }
    if (message.expectedUrl !== siteUrl(location.href)?.href) return;
    if (message.type === 'frameCheck') {
      respond(true);
      return;
    }
    if (message.type === 'frameGenerate') {
      // Same-origin frames may be targeted by the service worker; a
      // cross-origin frame never fills from a worker-sent message.
      respond(!crossOriginFrame && fillGenerated(message.password));
      return;
    }
    if (message.type === 'frameFill') {
      if (crossOriginFrame) {
        respond(false);
        return;
      }
      void fillLogin(message.uuid).then(respond);
      return true;
    }
  });

  const syncPosition = () => ui.position();
  window.addEventListener('scroll', syncPosition, { passive: true, capture: true });
  window.addEventListener('resize', syncPosition, { passive: true });
  darkScheme().addEventListener('change', () => ui.update(view));
  window.addEventListener('pagehide', () => {
    securityVersion++;
    lastUsername = undefined;
    // Stop watching only: a navigating login keeps its draft in the service
    // worker for the next page to offer.
    pendingOutcome?.cancel();
    pendingOutcome = undefined;
    ui.clearDraft();
    ui.close();
  });
  window.addEventListener('pageshow', () => {
    void request<ViewState>({ type: 'state' }).then(update).catch(() => {});
    checkDraft();
    scheduleWarm();
  });

  let warmTimer: ReturnType<typeof setTimeout> | undefined;
  function scheduleWarm() {
    if (window !== window.top || view.connection !== 'connected' || document.visibilityState === 'hidden') return;
    clearTimeout(warmTimer);
    warmTimer = setTimeout(() => {
      const url = siteUrl(location.href)?.href;
      if (!url || url === warmedUrl) return;
      const eligible = [...document.querySelectorAll('input')].some(input => {
        const kind = formKind(input);
        return kind === 'password' || kind === 'username' && input.autocomplete.endsWith('username')
          || kind === 'otp' && view.settings.otp;
      });
      if (!eligible) return;
      warmedUrl = url;
      void request<Listing>({ type: 'matches' }).catch(() => {});
    }, 160);
  }

  const observer = new MutationObserver(() => {
    if (field && !field.isConnected) setField();
    else if (field) ui.position();
    scheduleWarm();
  });
  observer.observe(document.documentElement, { childList: true, subtree: true });
  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'visible') {
      scheduleWarm();
      pendingDraftCheck = setTimeout(checkDraft, 250);
    } else ui.close();
  });

  const active = deepActiveInput();
  if (active && formKind(active)) setField(active);
  void request<ViewState>({ type: 'state' }).then(state => {
    update(state);
    checkDraft();
    scheduleWarm();
  }).catch(() => {});
}
