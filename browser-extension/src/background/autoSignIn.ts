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

import type { EntrySummary, FieldKind, FormIntent, Settings } from '../shared/contract';
import { hostOf, registrableDomain } from '../shared/psl';
import type { FillOutcome } from './fill';
import { PersistedMap } from './sessionStore';
import type { KeyValueArea } from './sessionStore';
import { sameAccount } from './signIn';

/**
 * "Sign in automatically": one pick signs you in. When the person picks a
 * login, its frame fills the account and presses Next; when the password
 * step appears (the same page or a new one), the password is filled and
 * Sign in pressed; when a one-time code is asked for and the item has one,
 * it is filled and submitted. Then it stops.
 *
 * It only ever continues a pick made in the last minute or so, never
 * starts on a page load, presses each step's button once, and never
 * retries a password: a password step that comes back after Sign in ends
 * the run. CAPTCHAs, passkey prompts and anything the content script does
 * not recognise stop it too; the person carries on by hand.
 */

export interface AutoRun {
  tabId: number;
  site: string;
  uuid: string;
  /** Account name of the picked login, checked against any account printed on step 2. */
  username?: string;
  hasTotp: boolean;
  /**
   * The next step to fill (and submit) when its page appears. `start` is
   * Open and fill: the item's first sign-in step, whatever it is.
   */
  next: 'start' | 'password' | 'otp';
  passwordSubmitted: boolean;
  until: number;
  /** For `start`: whether the first step may be pressed too. */
  submit?: boolean;
}

/** How long a step may take to appear after the previous press. */
export const STEP_WINDOW_MS = 60_000;
/** How long Open and fill waits for the opened site's sign-in form. */
export const OPEN_WINDOW_MS = 90_000;

export interface AutoSignInDeps {
  getSettings(): Promise<Settings>;
  /** Fill one frame, pressing its button when `submit` is set. */
  fillFrame(tabId: number, frameId: number, frameUrl: string, uuid: string, kind: 'login' | 'otp', submit: boolean):
  Promise<FillOutcome>;
  area?: KeyValueArea;
  now?(): number;
}

function secure(url: string): boolean {
  try {
    const parsed = new URL(url);
    return parsed.protocol === 'https:'
      || (parsed.protocol === 'http:' && ['localhost', '127.0.0.1'].includes(parsed.hostname));
  } catch {
    return false;
  }
}

/**
 * A one-time code step: a code form, or a code box with no password field
 * beside it. A password field that comes back with a code box is the
 * password step again (a wrong password), never a code step.
 */
function otpStep(frame: { intent: FormIntent; kinds: FieldKind[] }): boolean {
  return frame.intent === 'otp' || (frame.kinds.includes('otp') && !frame.kinds.includes('password'));
}

function listed(list: string[], url: string): boolean {
  const host = hostOf(url);
  const site = registrableDomain(url);
  return list.some(entry => entry === host || entry === site);
}

export class AutoSignIn {
  private readonly runs: PersistedMap<AutoRun>;
  /** One step at a time per tab, so two reports of a step can never both press. */
  private readonly queues = new Map<number, Promise<unknown>>();
  /**
   * The last sign-in step each tab reported. A page can show its next step
   * (a code box, say) before the background has recorded the press that
   * led there; that report is replayed once the press is recorded.
   */
  private readonly lastReport = new Map<number, {
    frame: { frameId: number; url: string; intent: FormIntent; kinds: FieldKind[]; account?: string }; at: number;
  }>();

  constructor(private readonly deps: AutoSignInDeps) {
    this.runs = new PersistedMap<AutoRun>('auto:', deps.area);
  }

  private now(): number {
    return this.deps.now?.() ?? Date.now();
  }

  /** Whether a pick of `entry` on `url` may press buttons. */
  async allowed(url: string, entry: Pick<EntrySummary, 'skipAutoSubmit'> | undefined): Promise<boolean> {
    if (!entry || entry.skipAutoSubmit || !secure(url)) return false;
    const settings = await this.deps.getSettings().catch(() => undefined);
    return !!settings?.autoSignIn && !listed(settings.autoSignInOffSites, url);
  }

  /** After a pick was filled: remember what comes next, or finish. */
  async picked(
    tabId: number, url: string, entry: Pick<EntrySummary, 'uuid' | 'hasTotp'> & { username?: string },
    outcome: FillOutcome, startedAt?: number,
  ): Promise<void> {
    await this.record(tabId, url, entry, outcome);
    // The next step may already be on screen: it was reported while the fill
    // and its press were still on their way back. Take it now.
    const last = this.lastReport.get(tabId);
    const run = await this.runs.get(String(tabId));
    if (!run || !last || startedAt === undefined || last.at < startedAt) return;
    if (registrableDomain(last.frame.url) !== run.site) return;
    const due = run.next === 'otp'
      ? otpStep(last.frame)
      : last.frame.intent === 'login' && last.frame.kinds.includes('password');
    if (due) void this.fieldsDetected(tabId, last.frame).catch(() => undefined);
  }

  private async record(
    tabId: number, url: string, entry: Pick<EntrySummary, 'uuid' | 'hasTotp'> & { username?: string },
    outcome: FillOutcome,
  ): Promise<void> {
    const site = registrableDomain(url);
    if (!site || !outcome.filled || !outcome.submitted) {
      await this.end(tabId);
      return;
    }
    const passwordSubmitted = outcome.submitted !== 'identifier';
    const username = entry.username ? { username: entry.username } : {};
    if (passwordSubmitted && !entry.hasTotp) {
      // Nothing more to do: a one-step sign-in was submitted.
      await this.runs.set(String(tabId), {
        tabId, site, uuid: entry.uuid, ...username, hasTotp: false, next: 'otp', passwordSubmitted: true,
        until: this.now() + STEP_WINDOW_MS,
      });
      return;
    }
    await this.runs.set(String(tabId), {
      tabId, site, uuid: entry.uuid, ...username, hasTotp: entry.hasTotp,
      next: passwordSubmitted ? 'otp' : 'password', passwordSubmitted,
      until: this.now() + STEP_WINDOW_MS,
    });
  }

  /**
   * Open and fill: the person opened `url` from the popup to sign in with
   * `entry`. Its first sign-in step is filled when it appears on that site
   * (pressed only when `submit`), then the run carries on as after a pick.
   */
  async opened(
    tabId: number, url: string, entry: Pick<EntrySummary, 'uuid' | 'hasTotp'> & { username?: string }, submit: boolean,
  ): Promise<void> {
    const site = registrableDomain(url);
    if (!site) return;
    await this.runs.set(String(tabId), {
      tabId, site, uuid: entry.uuid, ...(entry.username ? { username: entry.username } : {}),
      hasTotp: entry.hasTotp, next: 'start', passwordSubmitted: false, submit,
      until: this.now() + OPEN_WINDOW_MS,
    });
  }

  private async live(tabId: number, url: string): Promise<AutoRun | undefined> {
    const run = await this.runs.get(String(tabId));
    if (!run) return undefined;
    if (run.until <= this.now() || run.site !== registrableDomain(url)) {
      await this.end(tabId);
      return undefined;
    }
    return run;
  }

  /**
   * A frame of the tab reported its sign-in fields. Continue the run when
   * this is the step it waits for; stop it when the password step is back
   * after Sign in (a wrong password: never retried).
   */
  fieldsDetected(
    tabId: number, frame: { frameId: number; url: string; intent: FormIntent; kinds: FieldKind[]; account?: string },
  ): Promise<FillOutcome | undefined> {
    this.lastReport.set(tabId, { frame, at: this.now() });
    const previous = this.queues.get(tabId) ?? Promise.resolve();
    const next = previous.catch(() => undefined).then(() => this.step(tabId, frame));
    this.queues.set(tabId, next);
    void next.finally(() => {
      if (this.queues.get(tabId) === next) this.queues.delete(tabId);
    }).catch(() => undefined);
    return next;
  }

  private async step(
    tabId: number, frame: { frameId: number; url: string; intent: FormIntent; kinds: FieldKind[]; account?: string },
  ): Promise<FillOutcome | undefined> {
    if (frame.frameId !== 0) {
      // An embedded frame of another site (an ad, a chat, a second login) has no say in this sign-in.
      const current = await this.runs.get(String(tabId));
      if (current && current.site !== registrableDomain(frame.url)) return undefined;
    }
    const run = await this.live(tabId, frame.url);
    if (!run) return undefined;
    if (frame.intent === 'signup' || frame.intent === 'changePassword') {
      await this.end(tabId);
      return undefined;
    }
    // Enforce the "100% right account" rule on every step (including Open and fill):
    // if the page explicitly names a different account than the chosen item, stop immediately.
    if (frame.account && run.username && !sameAccount(run.username, frame.account)) {
      await this.end(tabId);
      return undefined;
    }
    if (run.next === 'start') {
      if (frame.intent !== 'login' && frame.intent !== 'identifierFirst') return undefined;
      // Claim the step first: a second report of the same form fills nothing.
      await this.end(tabId);
      const submit = run.submit === true;
      const startedAt = this.now();
      const outcome = await this.deps.fillFrame(tabId, frame.frameId, frame.url, run.uuid, 'login', submit);
      if (submit) await this.picked(tabId, frame.url, run, outcome, startedAt);
      return outcome;
    }
    if (otpStep(frame) && run.next === 'otp' && run.passwordSubmitted) {
      await this.end(tabId);
      if (!run.hasTotp) return undefined;
      return this.deps.fillFrame(tabId, frame.frameId, frame.url, run.uuid, 'otp', true);
    }
    if (frame.intent === 'login' && frame.kinds.includes('password')) {
      if (run.passwordSubmitted) {
        // The password step again after Sign in: wrong password. Stop for good.
        await this.end(tabId);
        return undefined;
      }
      if (run.next !== 'password') return undefined;
      // Claim the step before filling, so a second report can never press twice.
      await this.runs.set(String(tabId), { ...run, passwordSubmitted: true, next: 'otp', until: this.now() + STEP_WINDOW_MS });
      try {
        const outcome = await this.deps.fillFrame(tabId, frame.frameId, frame.url, run.uuid, 'login', true);
        if (!outcome.filled || outcome.submitted !== 'password' || !run.hasTotp) await this.end(tabId);
        return outcome;
      } catch (error) {
        await this.end(tabId);
        throw error;
      }
    }
    return undefined;
  }

  /** The page reported that the sign-in failed: never try again. */
  async failed(tabId: number): Promise<void> {
    await this.end(tabId);
  }

  async navigated(tabId: number, url: string): Promise<void> {
    const run = await this.runs.get(String(tabId));
    if (run && run.site !== registrableDomain(url)) {
      this.lastReport.delete(tabId);
      await this.end(tabId);
    }
  }

  async active(tabId: number): Promise<AutoRun | undefined> {
    return this.runs.get(String(tabId));
  }

  async end(tabId: number): Promise<void> {
    await this.runs.delete(String(tabId));
  }

  /** The tab is gone: forget its last report too. */
  async forget(tabId: number): Promise<void> {
    this.lastReport.delete(tabId);
    await this.end(tabId);
  }

  async endAll(): Promise<void> {
    this.lastReport.clear();
    for (const [key] of await this.runs.entries()) await this.runs.delete(key);
  }
}
