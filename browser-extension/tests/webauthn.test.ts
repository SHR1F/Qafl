import { afterEach, describe, expect, it, vi } from 'vitest';
import { base64url } from '../src/protocol/encoding';
import { credentialFromReply, serializePublicKey, validPublicKey } from '../src/content/webauthn';

const origin = 'https://sign-in.example.com';
const rpId = 'example.com';
const challenge = 'AQID';
const charset = new TextEncoder();

function stubCredentials() {
  vi.stubGlobal('PublicKeyCredential', class {});
  vi.stubGlobal('AuthenticatorAttestationResponse', class {});
  vi.stubGlobal('AuthenticatorAssertionResponse', class {});
}

async function reply(registration = false) {
  const hash = new Uint8Array(await crypto.subtle.digest('SHA-256', charset.encode(rpId)));
  const id = Uint8Array.of(7, 8, 9);
  const auth = new Uint8Array(registration ? 59 : 37);
  auth.set(hash);
  auth[32] = registration ? 0x45 : 0x05;
  if (registration) {
    auth[54] = id.length;
    auth.set(id, 55);
    auth[58] = 0xa0;
  }

  // Match the Desktop CBOR map with fmt=none, an empty attStmt, and an authData byte string.
  const attestation = Uint8Array.from([
    0xa3, 0x63, ...charset.encode('fmt'), 0x64, ...charset.encode('none'),
    0x67, ...charset.encode('attStmt'), 0xa0, 0x68, ...charset.encode('authData'),
    0x58, auth.length, ...auth,
  ]);
  return {
    id: base64url(id), type: 'public-key', authenticatorAttachment: 'platform',
    response: {
      clientDataJSON: base64url(charset.encode(JSON.stringify({
        type: registration ? 'webauthn.create' : 'webauthn.get', challenge, origin, crossOrigin: false,
      }))),
      authenticatorData: base64url(registration ? auth.slice(0, 37) : auth),
      attestationObject: base64url(attestation),
      signature: 'AQ', userHandle: '', publicKey: 'Aw', publicKeyAlgorithm: -7,
      clientExtensionResults: { credProps: { rk: true } },
    },
    auth,
  };
}

afterEach(() => vi.unstubAllGlobals());

describe('WebAuthn credential conversion', () => {
  it('encodes BufferSource slices and binary IDs with unpadded Base64url', () => {
    const view = new DataView(Uint8Array.of(0, 1, 2, 3, 0).buffer, 1, 3);
    const key: PublicKeyCredentialCreationOptions = {
      challenge: view, user: { id: Uint8Array.of(251, 255), name: 'alice', displayName: 'Alice' },
      rp: { id: rpId, name: 'Example' }, pubKeyCredParams: [{ alg: -7, type: 'public-key' }],
      excludeCredentials: [{ type: 'public-key', id: Uint8Array.of(7, 8, 9) }],
    };
    expect(serializePublicKey(key)).toMatchObject({
      challenge, user: { id: '-_8' }, excludeCredentials: [{ id: 'BwgJ' }],
    });
    expect(validPublicKey(serializePublicKey(key), new URL(origin), true)).toBe(true);
    expect(validPublicKey(serializePublicKey(key), new URL('https://unrelated.test'), true)).toBe(false);
  });

  it('leaves only requests for a security key or a phone to the browser', () => {
    const request = (hints?: string[]) => ({
      challenge: Uint8Array.of(1, 2, 3), rpId, ...(hints ? { hints } : {}),
    }) as PublicKeyCredentialRequestOptions;
    for (const hints of [undefined, [], ['client-device'], ['client-device', 'hybrid'], ['something-new']]) {
      expect(serializePublicKey(request(hints))).toMatchObject({ challenge, rpId });
    }
    for (const hints of [['security-key'], ['hybrid'], ['security-key', 'hybrid']]) {
      expect(() => serializePublicKey(request(hints))).toThrow('native WebAuthn');
    }
  });

  it('rehydrates assertion bytes, extension results and toJSON', async () => {
    stubCredentials();
    const value = await reply();
    const credential = await credentialFromReply(value, challenge, origin, rpId, false, 'required');
    const assertion = credential.response as AuthenticatorAssertionResponse;
    expect(new Uint8Array(credential.rawId)).toEqual(Uint8Array.of(7, 8, 9));
    expect(assertion.userHandle).toBeNull();
    expect(new Uint8Array(assertion.signature)).toEqual(Uint8Array.of(1));
    expect(credential.getClientExtensionResults()).toEqual({ credProps: { rk: true } });
    expect(credential.toJSON()).toMatchObject({ id: 'BwgJ', rawId: 'BwgJ', response: { signature: 'AQ' } });
  });

  it('extracts the attested authenticator data from the CBOR object', async () => {
    stubCredentials();
    const value = await reply(true);
    const credential = await credentialFromReply(value, challenge, origin, rpId, true);
    const attestation = credential.response as AuthenticatorAttestationResponse;
    expect(new Uint8Array(attestation.getAuthenticatorData())).toEqual(value.auth);
    expect(attestation.getPublicKeyAlgorithm()).toBe(-7);
    expect(credential.toJSON()).toMatchObject({ response: { authenticatorData: base64url(value.auth) } });
  });

  it('rejects a mismatched origin, challenge, RP hash, or attested credential ID', async () => {
    const value = await reply(true);
    await expect(credentialFromReply(value, 'AA', origin, rpId, true)).rejects.toThrow('did not match');
    await expect(credentialFromReply(value, challenge, 'https://other.example', rpId, true)).rejects.toThrow('did not match');
    await expect(credentialFromReply(value, challenge, origin, 'other.example', true)).rejects.toThrow('Invalid authenticator data');
    await expect(credentialFromReply({ ...value, id: 'AA' }, challenge, origin, rpId, true)).rejects.toThrow('Invalid attested credential ID');
  });
});
