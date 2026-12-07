import { describe, expect, it } from 'vitest';
import { base64, base64url, fromBase64, fromBase64url, incrementNonceLE, newKeyPair, openReply, randomNonce, seal } from '../src/protocol/crypto';

describe('Desktop wire cryptography', () => {
  it('round-trips UTF-8 JSON with independent NaCl box keypairs', () => {
    const client = newKeyPair();
    const server = newKeyPair();
    const sent = randomNonce();
    const reply = incrementNonceLE(sent);
    const fields = { login: 'مستخدم', secret: 'A4!ß' };
    const encrypted = seal(fields, reply, client.publicKey, server.secretKey);
    expect(openReply(encrypted, base64(reply), sent, server.publicKey, client.secretKey)).toEqual(fields);
  });

  it('increments byte zero and propagates little-endian carry without mutating the request', () => {
    const nonce = Uint8Array.from([255, 255, 3, ...new Uint8Array(21)]);
    expect([...incrementNonceLE(nonce).slice(0, 4)]).toEqual([0, 0, 4, 0]);
    expect([...nonce.slice(0, 4)]).toEqual([255, 255, 3, 0]);
  });

  it('wraps across exactly 24 bytes and rejects a wrong length', () => {
    expect(incrementNonceLE(new Uint8Array(24).fill(255))).toEqual(new Uint8Array(24));
    expect(() => incrementNonceLE(new Uint8Array(23))).toThrow('Invalid nonce length');
  });

  it('round-trips standard and URL-safe Base64 with their distinct alphabets', () => {
    const bytes = Uint8Array.of(251, 255);
    expect(base64(bytes)).toBe('+/8=');
    expect(base64url(bytes)).toBe('-_8');
    expect(fromBase64(base64(bytes))).toEqual(bytes);
    expect(fromBase64url(base64url(bytes))).toEqual(bytes);
    expect(() => fromBase64('-_8')).toThrow();
    expect(() => fromBase64url('+/8=')).toThrow();
    expect(() => fromBase64('+/8')).toThrow();
    expect(() => fromBase64url('-_9')).toThrow();
  });

  it('rejects altered ciphertext and a reply nonce unrelated to the request', () => {
    const client = newKeyPair();
    const server = newKeyPair();
    const sent = randomNonce();
    const reply = incrementNonceLE(sent);
    const encrypted = seal({ success: 'true' }, reply, client.publicKey, server.secretKey);
    const altered = fromBase64(encrypted);
    altered[0] ^= 1;
    expect(() => openReply(base64(altered), base64(reply), sent, server.publicKey, client.secretKey))
      .toThrow('Invalid encrypted reply');
    expect(() => openReply(encrypted, base64(sent), sent, server.publicKey, client.secretKey))
      .toThrow('Unexpected reply nonce');
  });
});
