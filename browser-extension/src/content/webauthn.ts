import { base64url, fromBase64url, isObject } from '../protocol/encoding';
import type { JsonObject } from '../protocol/encoding';

export const bridgeName = 'qafl-browser-webauthn-1';

function encodeBuffer(value: unknown): string {
  if (ArrayBuffer.isView(value)) return base64url(new Uint8Array(value.buffer, value.byteOffset, value.byteLength));
  if (value instanceof ArrayBuffer) return base64url(new Uint8Array(value));
  throw new Error('Expected a BufferSource');
}

function descriptors(entries: PublicKeyCredentialDescriptor[] | undefined) {
  return (entries ?? []).map(({ type, id, transports }) => ({ type, id: encodeBuffer(id), transports }));
}

export function serializePublicKey(key: PublicKeyCredentialCreationOptions | PublicKeyCredentialRequestOptions): JsonObject {
  const extensions = key.extensions;
  if (extensions && Object.keys(extensions).some(name => name !== 'credProps' && name !== 'uvm')) {
    throw new Error('Use native WebAuthn for this extension');
  }
  // The site asks for a security key or a phone, and not for a passkey on this device.
  const hints = 'hints' in key && Array.isArray(key.hints) ? key.hints : [];
  if (!hints.includes('client-device') && hints.some(hint => hint === 'security-key' || hint === 'hybrid')) {
    throw new Error('Use native WebAuthn for authenticator hints');
  }
  const common = { challenge: encodeBuffer(key.challenge), timeout: key.timeout, extensions };
  if ('user' in key) {
    if (key.attestation && key.attestation !== 'none' || key.authenticatorSelection?.authenticatorAttachment === 'cross-platform') {
      throw new Error('Use native WebAuthn for this authenticator');
    }
    return {
      ...common, rp: { id: key.rp.id, name: key.rp.name },
      user: { id: encodeBuffer(key.user.id), name: key.user.name, displayName: key.user.displayName },
      pubKeyCredParams: key.pubKeyCredParams.map(({ alg, type }) => ({ alg, type })),
      timeout: key.timeout, excludeCredentials: descriptors(key.excludeCredentials),
      authenticatorSelection: key.authenticatorSelection, attestation: key.attestation ?? 'none',
    };
  }
  return { ...common, rpId: key.rpId, allowCredentials: descriptors(key.allowCredentials), userVerification: key.userVerification };
}

export function validPublicKey(input: unknown, origin: URL, create: boolean): input is JsonObject {
  if (!isObject(input) || typeof input.challenge !== 'string' || input.challenge.length > 8192) return false;
  try {
    if (!fromBase64url(input.challenge).length) return false;
  } catch {
    return false;
  }
  const rp = create ? (isObject(input.rp) ? input.rp.id : null) : input.rpId;
  if (rp !== undefined && (typeof rp !== 'string' || !/^[a-z0-9.-]+$/i.test(rp)
    || !(origin.hostname === rp || origin.hostname.endsWith('.' + rp)))) return false;
  // Desktop validates that a parent RP domain is registrable using its suffix database.
  if (create && (!isObject(input.user) || typeof input.user.id !== 'string' || typeof input.user.name !== 'string'
    || !Array.isArray(input.pubKeyCredParams))) return false;
  return true;
}

function buffer(value: unknown): ArrayBuffer {
  if (typeof value !== 'string') throw new Error('Invalid WebAuthn bytes');
  const bytes = fromBase64url(value);
  if (!bytes.length) throw new Error('Missing WebAuthn bytes');
  return bytes.buffer;
}

// Desktop emits a definite-length CBOR map with fmt, attStmt, and authData.
function attestedAuthData(attestation: ArrayBuffer): ArrayBuffer {
  const input = new DataView(attestation);
  let offset = 0;
  function sizeOf(major: number): number {
    const head = input.getUint8(offset++);
    if (head >> 5 !== major) throw new Error('Unexpected CBOR type');
    switch (head & 31) {
      case 24: return input.getUint8(offset++);
      case 25: {
        const size = input.getUint16(offset);
        offset += 2;
        return size;
      }
      case 26: {
        const size = input.getUint32(offset);
        offset += 4;
        return size;
      }
      default:
        if ((head & 31) < 24) return head & 31;
        throw new Error('Unsupported CBOR length');
    }
  }
  function data(major: number) {
    const size = sizeOf(major);
    if (size > input.byteLength - offset) throw new Error('Truncated CBOR');
    const bytes = attestation.slice(offset, offset + size);
    offset += size;
    return bytes;
  }
  const decoder = new TextDecoder('utf-8', { fatal: true });
  const length = sizeOf(5);
  if (length !== 3) throw new Error('Unexpected attestation map');
  let authData: ArrayBuffer | undefined;
  for (let i = 0; i < length; i++) {
    const key = decoder.decode(data(3));
    if (key === 'fmt' && decoder.decode(data(3)) === 'none') continue;
    if (key === 'attStmt' && sizeOf(5) === 0) continue;
    if (key === 'authData' && !authData) {
      authData = data(2);
      continue;
    }
    throw new Error('Unexpected attestation member');
  }
  if (!authData || offset !== input.byteLength) throw new Error('Invalid attestation');
  return authData;
}

export async function credentialFromReply(
  value: unknown, challenge: string, origin: string, rpId: string, create: boolean, verification?: string,
): Promise<PublicKeyCredential> {
  if (!isObject(value) || value.type !== 'public-key' || typeof value.id !== 'string' || !isObject(value.response)) {
    throw new Error('Invalid Desktop credential');
  }
  const result = value.response;
  const rawId = buffer(value.id);
  const clientDataJSON = buffer(result.clientDataJSON);
  const attestation = create ? buffer(result.attestationObject) : undefined;
  const authenticatorData = attestation ? attestedAuthData(attestation) : buffer(result.authenticatorData);
  const client: unknown = JSON.parse(new TextDecoder('utf-8', { fatal: true }).decode(clientDataJSON));
  if (!isObject(client) || client.type !== (create ? 'webauthn.create' : 'webauthn.get')
    || client.challenge !== challenge || client.origin !== origin || client.crossOrigin !== false) {
    throw new Error('WebAuthn response did not match the request');
  }
  const rpHash = new Uint8Array(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(rpId)));
  const auth = new Uint8Array(authenticatorData);
  if (auth.length < 37 || !rpHash.every((byte, index) => byte === auth[index])
    || !(auth[32] & 1) || (verification === 'required' && !(auth[32] & 4))) {
    throw new Error('Invalid authenticator data');
  }
  if (create) {
    const idSize = (auth[53] << 8) | auth[54];
    if (!(auth[32] & 64) || idSize !== rawId.byteLength || auth.length <= 55 + idSize
      || base64url(auth.subarray(55, 55 + idSize)) !== value.id) {
      throw new Error('Invalid attested credential ID');
    }
  }
  const extensions = isObject(result.clientExtensionResults) ? result.clientExtensionResults : {};
  const prototype = create ? AuthenticatorAttestationResponse.prototype : AuthenticatorAssertionResponse.prototype;
  const response = Object.create(prototype);
  const fields: Record<string, PropertyDescriptor> = { clientDataJSON: { value: clientDataJSON, enumerable: true } };
  const json: JsonObject = { clientDataJSON: result.clientDataJSON, authenticatorData: base64url(auth) };
  if (attestation) {
    const publicKey = buffer(result.publicKey);
    if (typeof result.publicKeyAlgorithm !== 'number') throw new Error('Missing public key algorithm');
    fields.attestationObject = { value: attestation, enumerable: true };
    fields.getAuthenticatorData = { value: () => authenticatorData.slice(0) };
    fields.getPublicKey = { value: () => publicKey.slice(0) };
    fields.getPublicKeyAlgorithm = { value: () => result.publicKeyAlgorithm };
    fields.getTransports = { value: () => ['internal'] };
    Object.assign(json, {
      attestationObject: result.attestationObject, transports: ['internal'],
      publicKey: result.publicKey, publicKeyAlgorithm: result.publicKeyAlgorithm,
    });
  } else {
    fields.authenticatorData = { value: authenticatorData, enumerable: true };
    fields.signature = { value: buffer(result.signature), enumerable: true };
    fields.userHandle = { value: result.userHandle ? buffer(result.userHandle) : null, enumerable: true };
    Object.assign(json, { signature: result.signature, userHandle: result.userHandle || undefined });
  }
  Object.defineProperties(response, fields);

  const authenticatorAttachment = value.authenticatorAttachment === 'platform' ? 'platform' : null;
  return Object.defineProperties(Object.create(PublicKeyCredential.prototype), {
    id: { value: value.id, enumerable: true }, rawId: { value: rawId, enumerable: true },
    type: { value: 'public-key', enumerable: true }, response: { value: response, enumerable: true },
    authenticatorAttachment: { value: authenticatorAttachment, enumerable: true },
    getClientExtensionResults: { value: () => structuredClone(extensions) },
    toJSON: {
      value: () => ({
        id: value.id, rawId: value.id, type: 'public-key', authenticatorAttachment,
        clientExtensionResults: structuredClone(extensions), response: structuredClone(json),
      }),
    },
  }) as PublicKeyCredential;
}
