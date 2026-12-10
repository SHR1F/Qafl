// Qafl Browser 2.0: the only message shapes between content scripts, the popup, the
// in-page iframes (inline menu, save prompt) and the background. See docs/design/EXTENSION.md.
// Add a message here first; never send an untyped one.

/** Connection to Qafl for desktop, as the popup and the inline menu show it. */
export type Connection =
  | { kind: 'disconnected'; reason: 'noHost' | 'hostError' }
  | { kind: 'unassociated'; databaseName?: string }
  | { kind: 'locked' }
  | { kind: 'unlocked'; databases: string[] };

export type Compatibility = 'ok' | 'desktopTooOld' | 'extensionTooOld' | 'unknown';

export interface SessionState {
  connection: Connection;
  /** Desktop app version from the latest reply, when known. */
  desktopVersion?: string;
  /** 2 when the desktop answers qafl-capabilities, else 1 (site logins only). */
  protocol: 1 | 2;
  compatibility: Compatibility;
}

/** Never carries a secret. */
export interface EntrySummary {
  uuid: string;
  title: string;
  username: string;
  url: string;
  group: string;
  database: string;
  hasTotp: boolean;
  hasPasskey: boolean;
  favorite: boolean;
  expired: boolean;
}

export type SecretField = 'username' | 'password' | 'totp' | 'notes';

export interface EntrySecrets {
  uuid: string;
  username?: string;
  password?: string;
  totp?: string;
  totpPeriod?: number;
  totpRemaining?: number;
  notes?: string;
}

export interface PopupHome {
  site?: string; // registrable domain of the active tab, when it is http(s)
  forSite: EntrySummary[];
  favorites: EntrySummary[];
  recent: EntrySummary[];
}

export type FieldKind = 'username' | 'password' | 'newPassword' | 'otp';
export type FormIntent = 'login' | 'signup' | 'changePassword' | 'otp' | 'identifierFirst';

export interface GeneratorOptions {
  mode: 'password' | 'passphrase';
  length: number; // 8..64
  letters: boolean;
  digits: boolean;
  symbols: boolean;
  avoidLookAlikes: boolean;
  words: number; // 3..10
  separator: string;
  capitalize: boolean;
}

export interface Settings {
  fieldIcon: boolean;
  openMenuOnFocus: boolean;
  offerToSave: boolean;
  fieldIconOffSites: string[];
  neverSaveSites: string[];
  generator: GeneratorOptions;
}

export interface SaveDraft {
  site: string;
  url: string;
  username: string;
  password: string;
  /** Set when a login for this site and username already exists with another password. */
  updateUuid?: string;
}

export interface Group {
  name: string;
  uuid: string;
  path: string;
}

/** Requests to the background, each with its typed reply. */
export interface Requests {
  getSession: { req: {}; res: SessionState };
  connect: { req: {}; res: SessionState }; // runs associate; the desktop shows its own confirmation
  unlock: { req: {}; res: SessionState }; // asks the desktop to show its unlock screen
  popupHome: { req: { tabId: number }; res: PopupHome };
  search: { req: { query: string; limit: number }; res: EntrySummary[] };
  siteLogins: { req: { url: string }; res: EntrySummary[] };
  secrets: { req: { uuid: string; fields: SecretField[] }; res: EntrySecrets };
  copy: { req: { uuid: string; field: 'username' | 'password' | 'totp' }; res: { clearsInSeconds: number } };
  fillTab: { req: { tabId: number; uuid: string; kind: 'login' | 'otp' }; res: { filled: boolean } };
  fillGenerated: { req: { tabId: number; password: string }; res: { filled: boolean } };
  openInQafl: { req: { uuid: string }; res: {} };
  generate: { req: { options: GeneratorOptions }; res: { password: string; strengthBits: number } };
  groups: { req: {}; res: Group[] };
  saveLogin: { req: { draft: SaveDraft; title: string; groupUuid?: string }; res: { saved: boolean } };
  neverSave: { req: { site: string }; res: {} };
  getSettings: { req: {}; res: Settings };
  setSettings: { req: { patch: Partial<Settings> }; res: Settings };
}

export type RequestName = keyof Requests;
export type Request<K extends RequestName = RequestName> = { type: K } & Requests[K]['req'];
export type Reply<K extends RequestName> = { ok: true; value: Requests[K]['res'] } | { ok: false; error: string };

/** One-way events from the background (to the popup, frames and content scripts). */
export type BackgroundEvent =
  | { type: 'sessionChanged'; session: SessionState }
  | { type: 'saveDraft'; draft: SaveDraft } // to the top frame of the tab: show the save/update prompt
  | { type: 'fill'; uuid: string; username?: string; password?: string; totp?: string } // to the frame that asked
  | { type: 'fillGenerated'; password: string };

/** Events a content script sends about the page (fire-and-forget). */
export type PageEvent =
  | { type: 'fieldsDetected'; intent: FormIntent; kinds: FieldKind[] }
  | { type: 'loginSubmitted'; url: string; username: string; password: string; intent: FormIntent }
  | { type: 'loginSucceeded'; url: string }
  | { type: 'loginFailed'; url: string }
  | { type: 'identifierEntered'; url: string; username: string };

/**
 * A WebAuthn call relayed from the page's top frame. The background takes the origin from the
 * sender, never from the message. Replies { ok: true, value: credential | null }.
 */
export type PasskeyRequest = {
  type: 'passkey';
  action: 'passkeys-get' | 'passkeys-register';
  publicKey: Record<string, unknown>;
};

/** Messages between a content script and its own inline-menu or prompt iframe (via the background). */
export type MenuMessage =
  | { type: 'menuOpen'; token: string; kind: FieldKind; url: string }
  | { type: 'menuSelect'; token: string; uuid: string; isTrusted: boolean }
  | { type: 'menuUseGenerated'; token: string; password: string; isTrusted: boolean }
  | { type: 'menuClose'; token: string }
  | { type: 'promptDone'; token: string };

/** Typed send helper used by every UI surface. */
export async function request<K extends RequestName>(
  type: K,
  req: Requests[K]['req'],
): Promise<Requests[K]['res']> {
  const reply = (await chrome.runtime.sendMessage({ type, ...req })) as Reply<K> | undefined;
  if (!reply) throw new Error('No reply from background');
  if (!reply.ok) throw new Error(reply.error);
  return reply.value;
}
