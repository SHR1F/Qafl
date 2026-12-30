import { base64url, isObject, randomNonce } from '../protocol/encoding';
import type { JsonObject } from '../protocol/encoding';
import { bridgeName, credentialFromReply, serializePublicKey } from './webauthn';

function install() {
  const credentials = navigator.credentials;
  if (!credentials || !window.isSecureContext || window.origin !== location.origin || window !== window.top) return;

  let channel: { port: MessagePort; nonce: string } | undefined;
  let accept: () => void;
  const offered = new Promise<void>(resolve => { accept = resolve; });
  const pending = new Map<string, (value: unknown) => void>();
  let busy = false;

  const onOffer = (event: MessageEvent<unknown>) => {
    if (channel || !event.isTrusted || event.source !== window || event.origin !== location.origin || event.ports.length !== 1
      || !isObject(event.data) || event.data.bridge !== bridgeName || event.data.type !== 'offer'
      || typeof event.data.nonce !== 'string' || !/^[\w-]{32}$/.test(event.data.nonce)) return;
    const { nonce } = event.data;
    const [port] = event.ports;
    channel = { port, nonce };
    window.removeEventListener('message', onOffer);
    port.onmessage = ({ data }: MessageEvent<unknown>) => {
      if (!isObject(data) || data.nonce !== nonce || typeof data.id !== 'string') return;
      pending.get(data.id)?.(data.credential);
    };
    accept();
  };
  window.addEventListener('message', onOffer);

  /**
   * The page lets the person pick a passkey from the sign-in field (conditional mediation). The
   * browser's own list keeps working; choosing "Use a passkey" in Qafl's menu can answer instead,
   * and whichever answers first ends the other.
   */
  function offer(
    native: (options?: CredentialRequestOptions) => Promise<Credential | null>, receiver: CredentialsContainer,
    options: CredentialRequestOptions, key: PublicKeyCredentialRequestOptions, payload: JsonObject,
  ): Promise<Credential | null> {
    const own = new AbortController();
    const signal = options.signal;
    const stop = () => own.abort(signal?.reason);
    signal?.addEventListener('abort', stop, { once: true });
    const id = base64url(randomNonce());
    const browser: Promise<Credential | null> = Reflect.apply(native, receiver, [{ ...options, signal: own.signal }]);
    return new Promise((resolve, reject) => {
      let over = false;
      const end = () => {
        over = true;
        pending.delete(id);
        signal?.removeEventListener('abort', stop);
        channel?.port.postMessage({ nonce: channel.nonce, id, op: 'withdraw' });
      };
      browser.then(
        value => { if (!over) { end(); resolve(value); } },
        error => { if (!over) { end(); reject(error); } },
      );
      void offered.then(() => {
        if (over || !channel) return;
        pending.set(id, value => {
          if (over || !value) return;
          void credentialFromReply(value, String(payload.challenge), location.origin, key.rpId ?? location.hostname, false,
            key.userVerification).then(response => {
            const allowed = payload.allowCredentials;
            if (over || (Array.isArray(allowed) && allowed.length
              && !allowed.some(descriptor => isObject(descriptor) && descriptor.id === response.id))) return;
            end();
            own.abort();
            resolve(response);
          }, () => {});
        });
        channel.port.postMessage({ nonce: channel.nonce, id, op: 'offer', publicKey: payload });
      });
    });
  }

  async function invoke<O extends CredentialCreationOptions | CredentialRequestOptions>(
    native: (options?: O) => Promise<Credential | null>, receiver: CredentialsContainer,
    options: O | undefined, create: boolean,
  ): Promise<Credential | null> {
    const fallback = () => Reflect.apply(native, receiver, [options]);
    const key = options?.publicKey;
    const signal = options?.signal;
    const mediation = options && 'mediation' in options ? options.mediation : undefined;
    const conditional = mediation === 'conditional' && !create;
    if (!key || receiver !== credentials || (busy && !conditional) || signal?.aborted
      || (mediation === 'conditional' && create) || mediation === 'silent') return fallback();

    let payload: JsonObject;
    try {
      payload = serializePublicKey(key);
      if (JSON.stringify(payload).length > 65_536) return fallback();
    } catch {
      return fallback();
    }
    if (conditional) {
      return offer(native as typeof nativeGet, receiver, options as CredentialRequestOptions,
        key as PublicKeyCredentialRequestOptions, payload);
    }

    busy = true;
    let timer: ReturnType<typeof setTimeout> | undefined;
    const id = base64url(randomNonce());
    let abort: (() => void) | undefined;
    try {
      if (!channel) await Promise.race([offered, new Promise(resolve => { timer = setTimeout(resolve, 1400); })]);
      clearTimeout(timer);
      if (!channel || signal?.aborted) return fallback();
      const { port, nonce } = channel;
      const result = await new Promise<unknown>(resolve => {
        abort = () => resolve(null);
        signal?.addEventListener('abort', abort, { once: true });
        pending.set(id, resolve);
        timer = setTimeout(abort, Math.min(90_000, Math.max(1, key.timeout ?? 60_000)));
        port.postMessage({ nonce, id, op: create ? 'create' : 'get', publicKey: payload });
      });
      if (!result || signal?.aborted) return fallback();
      const rpId = 'rp' in key ? key.rp.id : key.rpId;
      const verification = 'user' in key ? key.authenticatorSelection?.userVerification : key.userVerification;
      const response = await credentialFromReply(result, String(payload.challenge), location.origin,
        rpId ?? location.hostname, create, verification);
      const ids = create ? payload.excludeCredentials : payload.allowCredentials;
      if (Array.isArray(ids) && ids.length
        && ids.some(descriptor => isObject(descriptor) && descriptor.id === response.id) === create) return fallback();
      return signal?.aborted ? fallback() : response;
    } catch {
      return fallback();
    } finally {
      clearTimeout(timer);
      if (abort) signal?.removeEventListener('abort', abort);
      pending.delete(id);
      busy = false;
    }
  }

  const nativeCreate = credentials.create;
  const nativeGet = credentials.get;
  Object.defineProperties(credentials, {
    create: {
      configurable: true, writable: true,
      value(this: CredentialsContainer, options?: CredentialCreationOptions) {
        return invoke(nativeCreate, this, options, true);
      },
    },
    get: {
      configurable: true, writable: true,
      value(this: CredentialsContainer, options?: CredentialRequestOptions) {
        return invoke(nativeGet, this, options, false);
      },
    },
  });
}

install();
