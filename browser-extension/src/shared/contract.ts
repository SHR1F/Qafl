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
  /** Desktop capability flags reported by qafl-capabilities, when known. */
  features?: string[];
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
  /** The item says never to submit its form automatically. */
  skipAutoSubmit?: boolean;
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

/**
 * Which logins to offer on a page, given the account being signed in to.
 * open: no account known, every login for the site is offered.
 * exact / several: only the logins for that account are offered first.
 * none: the account has no saved login; others is never offered first.
 */
export interface AccountMatch {
  mode: 'open' | 'exact' | 'several' | 'none';
  /** Where the account came from: an earlier pick, the page, or what was typed. */
  basis?: 'picked' | 'page' | 'typed';
  /** The account name, for "No saved password for ...". */
  identifier?: string;
  /** In "open" mode: the item last picked on this site, listed first ("Last used here"). */
  lastUsed?: string;
  matches: EntrySummary[];
  others: EntrySummary[];
}

/** A saved site that the page's address passes itself off as (shared/lookAlike.ts). */
export interface LookAlike {
  uuid: string;
  title: string;
  /** The saved site, as it is written in an address bar. */
  site: string;
}

export interface PopupHome {
  site?: string; // registrable domain of the active tab, when it is http(s)
  /** Logins to offer for the site: only the signing-in account's when one is known. */
  forSite: EntrySummary[];
  /** The site's other logins when an account is known (shown behind "Other accounts"). */
  otherAccounts?: EntrySummary[];
  /** The account being signed in to, when known. */
  account?: { mode: AccountMatch['mode']; identifier?: string };
  favorites: EntrySummary[];
  recent: EntrySummary[];
  /** How many items the vault holds, when the list was not cut short (fewer than 50). */
  total?: number;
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

/** Settings → Language. 'auto' follows the browser's language, never the page's. */
export type LanguageSetting = 'auto' | 'en' | 'ar';

export interface Settings {
  language: LanguageSetting;
  fieldIcon: boolean;
  openMenuOnFocus: boolean;
  offerToSave: boolean;
  /** After you pick a login, press Next / Sign in for you (see autoSignIn.ts). */
  autoSignIn: boolean;
  fieldIconOffSites: string[];
  neverSaveSites: string[];
  /** Sites where a pick only fills and never presses a button. */
  autoSignInOffSites: string[];
  /** Seconds before a copied password, code or note is cleared from the clipboard; 0 = never. */
  clipboardClearSeconds: ClipboardClearSeconds;
  generator: GeneratorOptions;
}

export type ClipboardClearSeconds = 0 | 10 | 30 | 60;
export const CLIPBOARD_CLEAR_CHOICES: readonly ClipboardClearSeconds[] = [10, 30, 60, 0];

export interface SaveDraft {
  site: string;
  url: string;
  username: string;
  password: string;
  /** Set when a login for this site and username already exists with another password. */
  updateUuid?: string;
}

/** A saved login of the site the save card could update instead (never its password). */
export interface SaveTarget {
  uuid: string;
  title: string;
  username: string;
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
  lock: { req: {}; res: SessionState }; // locks the vault in Qafl for desktop
  popupHome: { req: { tabId: number }; res: PopupHome };
  search: { req: { query: string; limit: number }; res: EntrySummary[] };
  siteLogins: { req: { url: string }; res: EntrySummary[] };
  /** The inline menu's logins, matched to the account being signed in to. */
  menuLogins: { req: { token: string }; res: AccountMatch };
  /** How many passkeys the vault holds for the menu's page. */
  menuPasskeys: { req: { token: string }; res: { count: number } };
  /** Asked where nothing is saved for the page: by the menu with its token, by the popup with its tab. */
  lookAlike: { req: { token?: string; tabId?: number }; res: LookAlike | null };
  /** "This is right": no warning about this page's site again. */
  siteIsRight: { req: { token?: string; tabId?: number }; res: {} };
  secrets: { req: { uuid: string; fields: SecretField[] }; res: EntrySecrets };
  copy: { req: { uuid: string; field: 'username' | 'password' | 'totp' }; res: { clearsInSeconds: number } };
  fillTab: { req: { tabId: number; uuid: string; kind: 'login' | 'otp' }; res: { filled: boolean } };
  fillGenerated: { req: { tabId: number; password: string }; res: { filled: boolean } };
  openInQafl: { req: { uuid: string }; res: {} };
  /** Open the item's site in a new tab and fill its sign-in there when it appears. */
  openAndFill: { req: { uuid: string }; res: { opened: boolean } };
  generate: { req: { options: GeneratorOptions }; res: { password: string; strengthBits: number } };
  groups: { req: {}; res: Group[] };
  /** The save card's choices: the logins already saved for the tab's pending sign-in. */
  saveTargets: { req: {}; res: SaveTarget[] };
  saveLogin: { req: { draft: SaveDraft; title: string; groupUuid?: string }; res: { saved: boolean; undo?: boolean } };
  /** Take back what this tab's save card saved a moment ago. */
  undoSave: { req: {}; res: { undone: boolean } };
  neverSave: { req: { site: string }; res: {} };
  getSettings: { req: {}; res: Settings };
  /** A description of the tab's sign-in structure, with no values, for the person to copy. */
  siteReport: { req: { tabId: number }; res: { text: string } };
  setSettings: { req: { patch: Partial<Settings> }; res: Settings };
}

export type RequestName = keyof Requests;
export type Request<K extends RequestName = RequestName> = { type: K } & Requests[K]['req'];
export type Reply<K extends RequestName> = { ok: true; value: Requests[K]['res'] } | { ok: false; error: string };

/** One-way events from the background (to the popup, frames and content scripts). */
export type BackgroundEvent =
  | { type: 'sessionChanged'; session: SessionState }
  | { type: 'saveDraft'; draft: SaveDraft } // to the top frame of the tab: show the save/update prompt
  | { type: 'withdrawDraft' } // to the top frame: the sign-in did not work after all, close that prompt
  | { type: 'fill'; uuid: string; username?: string; password?: string; totp?: string; submit?: boolean } // to the frame that asked
  | { type: 'fillGenerated'; password: string }
  /** Ask a frame for its sign-in structure ("Report a problem on this site"); answered with text. */
  | { type: 'describe' };

/** Events a content script sends about the page (fire-and-forget). */
export type PageEvent =
  /** `afterSubmit`: a login was already submitted from this same page (it did not load again since). */
  | { type: 'fieldsDetected'; intent: FormIntent; kinds: FieldKind[]; account?: string; afterSubmit?: boolean }
  | { type: 'loginSubmitted'; url: string; username: string; password: string; intent: FormIntent }
  | { type: 'loginSucceeded'; url: string }
  | { type: 'loginFailed'; url: string }
  | { type: 'identifierEntered'; url: string; username: string }
  /** The account the page shows on a sign-in step ('' when it shows none). */
  | { type: 'pageAccount'; url: string; account: string };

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
  | { type: 'menuOpen'; token: string; kind: FieldKind; url: string; account?: string }
  | { type: 'menuSelect'; token: string; uuid: string; isTrusted: boolean; confirmed?: boolean; otherSite?: boolean }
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
