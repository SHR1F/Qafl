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

import type { BackgroundEvent, EntrySummary, FieldKind, FormIntent } from '../shared/contract';
import { hostOf, registrableDomain } from '../shared/psl';
import type { Session } from './session';
import type { KeyValueArea } from './sessionStore';

/** A frame (from its fieldsDetected report) that can receive fills. */
export interface FrameInfo {
  tabId: number;
  frameId: number;
  url: string;
  origin: string;
  intent: FormIntent;
  kinds: FieldKind[];
  ts: number;
}

export class FrameRegistry {
  private frames = new Map<string, FrameInfo>();
  private hydrated = new Set<number>();
  private tabEpoch = new Map<number, number>();

  /**
   * `area` (chrome.storage.session in the extension) keeps the list across
   * service-worker restarts, so a fill a minute after the page loaded still
   * finds the frame that holds the form.
   */
  constructor(private readonly area?: KeyValueArea) {}

  record(frame: FrameInfo): void {
    const epoch = this.tabEpoch.get(frame.tabId) ?? 0;
    this.frames.set(frame.tabId + ':' + frame.frameId, frame);
    void this.persist(frame.tabId, epoch);
  }

  /** True if any recorded frame of `tabId` has sign-in / password / OTP fields. */
  hasLoginFrame(tabId: number): boolean {
    for (const frame of this.frames.values()) {
      if (frame.tabId === tabId && (frame.kinds.length > 0 || frame.intent === 'login' || frame.intent === 'identifierFirst')) {
        return true;
      }
    }
    return false;
  }

  /** Forget a tab's frames (navigation or tab close). */
  forgetTab(tabId: number): void {
    this.tabEpoch.set(tabId, (this.tabEpoch.get(tabId) ?? 0) + 1);
    const prefix = tabId + ':';
    for (const key of this.frames.keys()) {
      if (key.startsWith(prefix)) this.frames.delete(key);
    }
    this.hydrated.add(tabId);
    void this.area?.remove('frames:' + tabId).catch(() => {});
  }

  /** Load a tab's frames from session storage after a worker restart. */
  async hydrate(tabId: number): Promise<void> {
    if (!this.area || this.hydrated.has(tabId)) return;
    const epoch = this.tabEpoch.get(tabId) ?? 0;
    this.hydrated.add(tabId);
    try {
      const stored = (await this.area.get('frames:' + tabId))['frames:' + tabId];
      if ((this.tabEpoch.get(tabId) ?? 0) !== epoch || !Array.isArray(stored)) return;
      for (const frame of stored as FrameInfo[]) {
        const key = tabId + ':' + frame.frameId;
        if (frame.tabId === tabId && !this.frames.has(key)) this.frames.set(key, frame);
      }
    } catch {
      // Storage unavailable: the top frame stays the default target.
    }
  }

  private async persist(tabId: number, epoch: number): Promise<void> {
    if (!this.area || (this.tabEpoch.get(tabId) ?? 0) !== epoch) return;
    const list = [...this.frames.values()].filter(frame => frame.tabId === tabId);
    if ((this.tabEpoch.get(tabId) ?? 0) !== epoch) return;
    await this.area.set({ ['frames:' + tabId]: list }).catch(() => {});
  }

  /**
   * Frames of a tab in preference order for a fill: a frame that reported
   * fieldsDetected with a matching login/OTP intent first, then any
   * detected frame, then the top frame as the default target.
   */
  candidates(tabId: number, tabUrl: string, kind: 'login' | 'otp' | 'generated'): FrameInfo[] {
    const reported = [...this.frames.values()].filter(frame => frame.tabId === tabId)
      .sort((a, b) => a.frameId - b.frameId);
    const preferred = reported.filter(frame => kind === 'generated'
      ? frame.kinds.includes('newPassword')
      : kind === 'otp'
        ? frame.intent === 'otp'
        : frame.intent === 'login' || frame.intent === 'identifierFirst' || frame.kinds.includes('password'));
    const ordered = [...preferred, ...reported.filter(frame => !preferred.includes(frame))];
    const top: FrameInfo = {
      tabId, frameId: 0, url: tabUrl, origin: originOf(tabUrl), intent: 'login', kinds: [], ts: 0,
    };
    if (!ordered.some(frame => frame.frameId === 0)) ordered.push(top);
    return ordered;
  }
}

/** What a frame did with a fill: filled it, and maybe pressed its button. */
export interface FillOutcome {
  filled: boolean;
  /** The step whose button was pressed ("Sign in automatically"). */
  submitted?: 'identifier' | 'password' | 'otp';
  /** Why the button was not pressed, when asked to press it. */
  stop?: string;
  /** For a generated password: the account typed in the same form. */
  account?: string;
  /** For a generated password: the form changes an existing password. */
  change?: boolean;
}

/** Where a generated password went, and for which account. */
export interface GeneratedFill {
  filled: boolean;
  frameUrl?: string;
  account?: string;
  change?: boolean;
}

/**
 * A content script answers a fill with true or false, or with a
 * FillOutcome. Only an explicit false means "nothing filled here"; a frame
 * from an older build that answers nothing is treated as filled, as before.
 */
export function fillOutcome(reply: unknown): FillOutcome {
  if (reply === false) return { filled: false };
  if (typeof reply === 'object' && reply !== null && 'filled' in reply) {
    const value = reply as Record<string, unknown>;
    const submitted = value.submitted === 'identifier' || value.submitted === 'password' || value.submitted === 'otp'
      ? value.submitted : undefined;
    return {
      filled: value.filled === true,
      ...(submitted ? { submitted } : {}),
      ...(typeof value.stop === 'string' ? { stop: value.stop.slice(0, 32) } : {}),
      ...(typeof value.account === 'string' && value.account ? { account: value.account.slice(0, 256) } : {}),
      ...(value.change === true ? { change: true } : {}),
    };
  }
  return { filled: true };
}

export function originOf(url: string): string {
  try {
    return new URL(url).origin;
  } catch {
    return '';
  }
}

function explicitPort(url: string): string {
  try {
    return new URL(url).port;
  } catch {
    return '';
  }
}

function isIpOrLocalhost(host: string): boolean {
  return host === 'localhost' || host.startsWith('[') || host.includes(':')
    || /^\d{1,3}(\.\d{1,3}){3}$/.test(host);
}

/**
 * Whether the tab's current URL still matches the item's site, checked
 * before any secret is sent: registrable domains must match (via the
 * bundled public suffix list). For localhost/IP sites the host and any
 * explicit port must match too, so a login for one local dev server is
 * never filled into another.
 */
export function siteMatches(entryUrl: string, tabUrl: string): boolean {
  const entryHost = hostOf(entryUrl);
  const tabHost = hostOf(tabUrl);
  if (!entryHost || !tabHost) return false;
  if (registrableDomain(entryHost) !== registrableDomain(tabHost)) return false;
  if (isIpOrLocalhost(entryHost) || isIpOrLocalhost(tabHost) || !entryHost.includes('.') || !tabHost.includes('.')) {
    const entryPort = explicitPort(entryUrl);
    const tabPort = explicitPort(tabUrl);
    return entryHost === tabHost && (entryPort === '' || tabPort === '' || entryPort === tabPort);
  }
  const entryPort = explicitPort(entryUrl);
  const tabPort = explicitPort(tabUrl);
  return entryPort === '' || tabPort === '' || entryPort === tabPort;
}

/**
 * Ported cross-origin frame check: a frame from another origin may only
 * receive a fill when it is served over https (the top page may be http
 * localhost, in which case its frames are same-origin anyway).
 */
/** https, or a page on this computer. */
export function secureFrame(url: string): boolean {
  try {
    const parsed = new URL(url);
    return parsed.protocol === 'https:'
      || (parsed.protocol === 'http:' && ['localhost', '127.0.0.1', '[::1]'].includes(parsed.hostname));
  } catch {
    return false;
  }
}

export function crossOriginAllowed(frameUrl: string, topUrl: string): boolean {
  let frame: URL;
  let top: URL;
  try {
    frame = new URL(frameUrl);
    top = new URL(topUrl);
  } catch {
    return false;
  }
  if (frame.origin === top.origin) return true;
  return frame.protocol === 'https:';
}

export interface FillDeps {
  session: Session;
  frames: FrameRegistry;
  getTab(tabId: number): Promise<{ url?: string }>;
  sendToFrame(tabId: number, frameId: number, message: BackgroundEvent): Promise<unknown>;
}

/**
 * Sends secrets only inside a `fill` event, only to the frame that asked,
 * and only after the tab URL still matches the item's site.
 */
export class Filler {
  constructor(private readonly deps: FillDeps) {}

  /**
   * Whether an item may be filled on `url`: its own address is on that site,
   * or the desktop listed it for that site. The second covers an item with
   * additional addresses, whose summary names only the first one.
   */
  private belongsTo(summary: EntrySummary, url: string): boolean {
    return siteMatches(summary.url, url)
      || this.deps.session.offeredUrls(summary.uuid).some(offered => siteMatches(offered, url));
  }

  async fillTab(tabId: number, uuid: string, kind: 'login' | 'otp'): Promise<boolean> {
    return (await this.fillTabDetailed(tabId, uuid, kind)).filled;
  }

  /** fillTab, also reporting the frame filled and whether its button was pressed. */
  async fillTabDetailed(
    tabId: number, uuid: string, kind: 'login' | 'otp', submit = false,
  ): Promise<FillOutcome & { frameUrl?: string }> {
    const tab = await this.deps.getTab(tabId).catch(() => undefined);
    const tabUrl = tab?.url ?? '';
    if (!tabUrl) return { filled: false };

    let summary = this.deps.session.summaryFor(uuid);
    if (!summary) {
      const logins = await this.deps.session.siteLogins(tabUrl).catch(() => []);
      summary = logins.find(entry => entry.uuid === uuid);
    }
    if (!summary || !this.belongsTo(summary, tabUrl)) return { filled: false };

    await this.deps.frames.hydrate(tabId);
    const candidates = this.deps.frames.candidates(tabId, tabUrl, kind)
      .filter(frame => this.belongsTo(summary, frame.url) && crossOriginAllowed(frame.url, tabUrl));
    if (!candidates.length) return { filled: false };

    const secrets = await this.deps.session.entrySecrets(
      uuid, kind === 'otp' ? ['totp'] : ['username', 'password'],
    );
    if (kind === 'otp' && !secrets.totp) return { filled: false };
    for (const frame of candidates) {
      const event: BackgroundEvent = kind === 'otp'
        ? { type: 'fill', uuid, totp: secrets.totp }
        : { type: 'fill', uuid, username: secrets.username, password: secrets.password };
      if (submit) event.submit = true;
      try {
        // The content script answers false when nothing in that frame could
        // be filled (or the value did not stick); try the next frame then.
        const outcome = fillOutcome(await this.deps.sendToFrame(tabId, frame.frameId, event));
        if (outcome.filled) return { ...outcome, frameUrl: frame.url };
      } catch {
        // No content script in that frame; try the next candidate.
      }
    }
    return { filled: false };
  }

  /** Fill a specific frame that asked (inline menu selection). */
  async fillIntoFrame(
    tabId: number, frameId: number, frameUrl: string, uuid: string, kind: 'login' | 'otp',
  ): Promise<boolean> {
    return (await this.fillFrameDetailed(tabId, frameId, frameUrl, uuid, kind)).filled;
  }

  /** fillIntoFrame, reporting whether the frame pressed its button (submit: true). */
  async fillFrameDetailed(
    tabId: number, frameId: number, frameUrl: string, uuid: string, kind: 'login' | 'otp', submit = false,
    options: { otherSite?: boolean } = {},
  ): Promise<FillOutcome> {
    const tab = await this.deps.getTab(tabId).catch(() => undefined);
    const tabUrl = tab?.url ?? '';
    if (!tabUrl) return { filled: false };
    if (frameId === 0 ? !siteMatches(frameUrl, tabUrl) : !crossOriginAllowed(frameUrl, tabUrl)) {
      return { filled: false };
    }
    let summary = this.deps.session.summaryFor(uuid);
    if (!summary) {
      const logins = await this.deps.session.siteLogins(frameUrl).catch(() => []);
      summary = logins.find(entry => entry.uuid === uuid);
    }
    if (!summary) return { filled: false };
    if (options.otherSite) {
      // Confirmed by the person for this page: a login only, on a secure
      // page, and never pressed for them.
      if (kind !== 'login' || !secureFrame(frameUrl)) return { filled: false };
      submit = false;
    } else if (!this.belongsTo(summary, frameUrl)) {
      return { filled: false };
    }
    const secrets = await this.deps.session.entrySecrets(
      uuid, kind === 'otp' ? ['totp'] : ['username', 'password'],
    );
    if (kind === 'otp' && !secrets.totp) return { filled: false };
    const event: BackgroundEvent = kind === 'otp'
      ? { type: 'fill', uuid, totp: secrets.totp }
      : { type: 'fill', uuid, username: secrets.username, password: secrets.password };
    if (submit) event.submit = true;
    try {
      return fillOutcome(await this.deps.sendToFrame(tabId, frameId, event));
    } catch {
      return { filled: false };
    }
  }

  /** A frame's sign-in structure as text (never values); '' when it has no content script. */
  async describeFrame(tabId: number, frameId: number): Promise<string> {
    try {
      const reply = await this.deps.sendToFrame(tabId, frameId, { type: 'describe' });
      return typeof reply === 'string' ? reply.slice(0, 20_000) : '';
    } catch {
      return '';
    }
  }

  async fillGeneratedFrame(tabId: number, frameId: number, password: string): Promise<boolean> {
    return (await this.fillGeneratedFrameDetailed(tabId, frameId, password)).filled;
  }

  async fillGeneratedFrameDetailed(tabId: number, frameId: number, password: string): Promise<GeneratedFill> {
    try {
      const outcome = fillOutcome(await this.deps.sendToFrame(tabId, frameId, { type: 'fillGenerated', password }));
      return outcome.filled ? { filled: true, account: outcome.account, change: outcome.change } : { filled: false };
    } catch {
      return { filled: false };
    }
  }

  async fillGenerated(tabId: number, password: string): Promise<boolean> {
    return (await this.fillGeneratedDetailed(tabId, password)).filled;
  }

  async fillGeneratedDetailed(tabId: number, password: string): Promise<GeneratedFill> {
    const tab = await this.deps.getTab(tabId).catch(() => undefined);
    const tabUrl = tab?.url ?? '';
    if (!tabUrl) return { filled: false };
    await this.deps.frames.hydrate(tabId);
    const candidates = this.deps.frames.candidates(tabId, tabUrl, 'generated');
    for (const frame of candidates) {
      try {
        const outcome = fillOutcome(await this.deps.sendToFrame(tabId, frame.frameId, { type: 'fillGenerated', password }));
        if (outcome.filled) return { filled: true, frameUrl: frame.url, account: outcome.account, change: outcome.change };
      } catch {
        // Try the next candidate.
      }
    }
    return { filled: false };
  }
}
