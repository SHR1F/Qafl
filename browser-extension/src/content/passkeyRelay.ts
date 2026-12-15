import { base64url, isObject, randomNonce } from '../protocol/encoding';
import type { PasskeyRequest } from '../shared/contract';
import { bridgeName, validPublicKey } from './webauthn';

export function startPasskeyRelay(onPrompt?: (active: boolean) => void) {
  const nonce = base64url(randomNonce());
  const channel = new MessageChannel();
  const seen = new Set<string>();
  let busy = false;
  channel.port1.onmessage = async ({ data }: MessageEvent<unknown>) => {
    if (!isObject(data) || data.nonce !== nonce || typeof data.id !== 'string'
      || !/^[\w-]{32}$/.test(data.id) || !['create', 'get'].includes(String(data.op)) || seen.has(data.id)) return;
    const id = data.id;
    const reply = (credential: unknown) => channel.port1.postMessage({ nonce, id, credential });
    const create = data.op === 'create';
    let publicKey: Record<string, unknown> | undefined;
    try {
      if (!busy && validPublicKey(data.publicKey, new URL(location.href), create)
        && JSON.stringify(data.publicKey).length <= 65_536) {
        publicKey = data.publicKey;
      }
    } catch {
      publicKey = undefined;
    }
    if (!publicKey) {
      reply(null);
      return;
    }
    onPrompt?.(true);
    seen.add(id);
    if (seen.size > 64) seen.delete(seen.values().next().value!);
    busy = true;
    try {
      const message: PasskeyRequest = {
        type: 'passkey', action: create ? 'passkeys-register' : 'passkeys-get', publicKey,
      };
      const answer = (await chrome.runtime.sendMessage(message)) as { ok?: boolean; value?: unknown } | undefined;
      reply(answer?.ok ? answer.value ?? null : null);
    } catch {
      reply(null);
    } finally {
      busy = false;
      onPrompt?.(false);
    }
  };
  window.postMessage({ bridge: bridgeName, type: 'offer', nonce }, location.origin, [channel.port2]);
}
