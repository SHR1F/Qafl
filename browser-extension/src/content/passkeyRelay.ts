import { base64url, isObject, randomNonce } from '../protocol/encoding';
import type { PasskeyRequest } from '../shared/contract';
import { bridgeName, validPublicKey } from './webauthn';

export interface PasskeyRelay {
  /** The page is waiting for a passkey picked from its sign-in field. */
  offered(): boolean;
  /** Answer it: Qafl for desktop asks the person, and the page gets what they agree to. */
  use(): Promise<boolean>;
}

export function startPasskeyRelay(onPrompt?: (active: boolean) => void): PasskeyRelay {
  const nonce = base64url(randomNonce());
  const channel = new MessageChannel();
  const seen = new Set<string>();
  let busy = false;
  let waiting: { id: string; publicKey: Record<string, unknown> } | undefined;

  const reply = (id: string, credential: unknown) => channel.port1.postMessage({ nonce, id, credential });

  function checked(publicKey: unknown, create: boolean): Record<string, unknown> | undefined {
    try {
      return validPublicKey(publicKey, new URL(location.href), create) && JSON.stringify(publicKey).length <= 65_536
        ? publicKey : undefined;
    } catch {
      return undefined;
    }
  }

  async function ask(id: string, action: PasskeyRequest['action'], publicKey: Record<string, unknown>): Promise<boolean> {
    onPrompt?.(true);
    busy = true;
    let credential: unknown = null;
    try {
      const message: PasskeyRequest = { type: 'passkey', action, publicKey };
      const answer = (await chrome.runtime.sendMessage(message)) as { ok?: boolean; value?: unknown } | undefined;
      credential = answer?.ok ? answer.value ?? null : null;
    } catch {
      // The page falls back to the browser's own passkeys.
    } finally {
      busy = false;
      onPrompt?.(false);
    }
    reply(id, credential);
    return credential !== null;
  }

  channel.port1.onmessage = async ({ data }: MessageEvent<unknown>) => {
    if (!isObject(data) || data.nonce !== nonce || typeof data.id !== 'string' || !/^[\w-]{32}$/.test(data.id)) return;
    const { id, op } = data;
    if (op === 'withdraw') {
      if (waiting?.id === id) waiting = undefined;
      return;
    }
    if ((op !== 'create' && op !== 'get' && op !== 'offer') || seen.has(id)) return;
    const publicKey = op === 'offer' || !busy ? checked(data.publicKey, op === 'create') : undefined;
    if (!publicKey) {
      reply(id, null);
      return;
    }
    seen.add(id);
    if (seen.size > 64) seen.delete(seen.values().next().value!);
    if (op === 'offer') waiting = { id, publicKey };
    else await ask(id, op === 'create' ? 'passkeys-register' : 'passkeys-get', publicKey);
  };
  window.postMessage({ bridge: bridgeName, type: 'offer', nonce }, location.origin, [channel.port2]);

  return {
    offered: () => !!waiting && !busy,
    use: async () => (waiting && !busy ? ask(waiting.id, 'passkeys-get', waiting.publicKey) : false),
  };
}
