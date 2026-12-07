import nacl from 'tweetnacl';
import { base64, fromBase64, isObject } from './encoding';
import type { JsonObject } from './encoding';
export * from './encoding';

export const newKeyPair = () => nacl.box.keyPair();
export function incrementNonceLE(nonce: Uint8Array): Uint8Array<ArrayBuffer> {
  if (nonce.length !== 24) throw new Error('Invalid nonce length');
  const result = new Uint8Array(nonce);
  for (let i = 0; i < result.length; i++) {
    result[i]++;
    if (result[i] !== 0) break;
  }
  return result;
}

export function seal(value: JsonObject, nonce: Uint8Array, peer: Uint8Array, secret: Uint8Array): string {
  const bytes = new TextEncoder().encode(JSON.stringify(value));
  try {
    return base64(nacl.box(bytes, nonce, peer, secret));
  } finally {
    bytes.fill(0);
  }
}

export function openReply(
  message: string, responseNonce: string, requestNonce: Uint8Array, peer: Uint8Array, secret: Uint8Array,
): JsonObject {
  const nonce = incrementNonceLE(requestNonce);
  if (responseNonce !== base64(nonce)) throw new Error('Unexpected reply nonce');
  const bytes = nacl.box.open(fromBase64(message), nonce, peer, secret);
  if (!bytes) throw new Error('Invalid encrypted reply');
  try {
    const value: unknown = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(bytes));
    if (!isObject(value)) throw new Error('Invalid encrypted payload');
    return value;
  } finally {
    bytes.fill(0);
  }
}
