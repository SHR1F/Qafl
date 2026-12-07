export type Connection = 'disconnected' | 'unpaired' | 'locked' | 'connected';
export type Theme = 'system' | 'light' | 'dark';
export type Language = 'en' | 'ar';

export const defaults = {
  theme: 'system' as Theme,
  language: 'en' as Language,
  inline: true,
  save: true,
  otp: true,
  passkeys: true,
  autoSubmit: false,
  neverAsk: [] as string[],
};
export type Settings = typeof defaults;

export interface Pairing {
  id: string;
  idKey: string;
  dbHash: string;
  vaultName: string;
}

export interface ViewState {
  connection: Connection;
  vaultName: string;
  id: string;
  settings: Settings;
}

export interface LoginSummary {
  uuid: string;
  title: string;
  username: string;
  hasOtp: boolean;
  expired: boolean;
}

export interface Login extends LoginSummary {
  password: string;
  skipAutoSubmit: boolean;
}

export interface SaveDraft {
  token: string;
  title: string;
  username: string;
  password: string;
  updateUsername?: string;
}

export interface Listing {
  entries: LoginSummary[];
  url: string;
  host: string;
  tabId?: number;
  state: ViewState;
}

type Signal<T extends string> = { [K in T]: { type: K } }[T];

export type RuntimeRequest =
  | Signal<'state' | 'retry' | 'pair' | 'unlock' | 'lock' | 'disconnect' | 'matches' | 'draft'>
  | { type: 'preferences'; patch: Partial<Settings> }
  | { type: 'copyPassword' | 'copyOtp' | 'popupFill'; uuid: string; expectedUrl: string; tabId?: number }
  | { type: 'generatedFill'; password: string; expectedUrl: string; tabId?: number }
  | { type: 'fill'; uuid: string; kind: 'login' | 'otp' }
  | { type: 'submit'; username: string; password: string }
  | { type: 'rememberStep'; username: string }
  | { type: 'save'; token: string; title: string; username: string; password: string }
  | (Signal<'dismiss' | 'never'> & { token: string })
  | { type: 'passkey'; action: 'passkeys-get' | 'passkeys-register'; publicKey: Record<string, unknown> };

export type FrameMessage =
  | { type: 'stateChanged'; state: ViewState }
  | { type: 'draftAvailable' }
  | { type: 'frameCheck'; expectedUrl: string }
  | { type: 'frameFill'; expectedUrl: string; uuid: string }
  | { type: 'frameGenerate'; expectedUrl: string; password: string };

export async function request<T>(message: RuntimeRequest): Promise<T> {
  const reply = await chrome.runtime.sendMessage(message) as { ok: boolean; value: T } | undefined;
  if (!reply?.ok) throw new Error('Request failed');
  return reply.value;
}

export function siteUrl(raw: string | undefined): URL | undefined {
  if (!raw) return;
  try {
    const url = new URL(raw);
    if (url.origin === 'null' || url.username || url.password) return;
    if (url.protocol !== 'https:' && !(url.protocol === 'http:' && ['localhost', '127.0.0.1'].includes(url.hostname))) {
      return;
    }
    url.hash = '';
    url.search = '';
    return url;
  } catch {
    return;
  }
}

export function safeSettings(value: unknown): Settings {
  const input = typeof value === 'object' && value !== null ? value as Partial<Settings> : {};
  return {
    theme: ['system', 'light', 'dark'].includes(input.theme ?? '') ? input.theme! : defaults.theme,
    language: input.language === 'ar' ? 'ar' : 'en',
    inline: typeof input.inline === 'boolean' ? input.inline : defaults.inline,
    save: typeof input.save === 'boolean' ? input.save : defaults.save,
    otp: typeof input.otp === 'boolean' ? input.otp : defaults.otp,
    passkeys: typeof input.passkeys === 'boolean' ? input.passkeys : defaults.passkeys,
    autoSubmit: input.autoSubmit === true,
    neverAsk: Array.isArray(input.neverAsk)
      ? [...new Set(input.neverAsk.flatMap(origin => typeof origin === 'string' && siteUrl(origin)?.origin === origin ? [origin] : []))]
      : [],
  };
}
