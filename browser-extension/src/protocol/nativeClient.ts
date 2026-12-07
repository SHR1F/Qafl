import nacl from 'tweetnacl';
import { base64, fromBase64, incrementNonceLE, isObject, newKeyPair, openReply, randomNonce, seal } from './crypto';
import type { JsonObject } from './crypto';

export const NATIVE_HOST = 'org.keepassxc.keepassxc_browser';
export type NativeEvent = 'database-locked' | 'database-unlocked' | 'disconnected';
type Envelope = Record<string, string>;
type NativePort = Pick<chrome.runtime.Port, 'postMessage' | 'disconnect' | 'onMessage' | 'onDisconnect'>;

export class NativeError extends Error {
  constructor(readonly code: number) {
    super('Desktop error ' + code);
    this.name = 'NativeError';
  }
}

interface Session {
  port: NativePort;
  clientID: string;
  keys: ReturnType<typeof newKeyPair>;
  peer?: Uint8Array;
}

interface Pending {
  session: Session;
  action: string;
  resolve: (value: JsonObject) => void;
  reject: (error: Error) => void;
  timer: ReturnType<typeof setTimeout>;
}

export class NativeClient {
  private session?: Session;
  private pending?: Pending;
  private tail: Promise<unknown> = Promise.resolve();
  private generation = 0;

  constructor(
    private readonly onEvent: (event: NativeEvent) => void,
    private readonly connect = (): NativePort => chrome.runtime.connectNative(NATIVE_HOST),
  ) {}

  request(action: string, fields: JsonObject = {}, triggerUnlock = false): Promise<JsonObject> {
    const generation = this.generation;
    const result = this.tail.then(async () => {
      if (generation !== this.generation) throw new Error('Native session ended');
      try {
        const session = await this.handshake();
        if (session !== this.session || !session.peer) throw new Error('Native session ended');
        const nonce = randomNonce();
        const payload: JsonObject = { ...fields, action };
        if (action === 'associate') payload.key = base64(session.keys.publicKey);
        const reply = await this.exchange(session, {
          action,
          message: seal(payload, nonce, session.peer, session.keys.secretKey),
          nonce: base64(nonce),
          clientID: session.clientID,
          ...(triggerUnlock ? { triggerUnlock: 'true' } : {}),
        });
        if (typeof reply.message !== 'string' || typeof reply.nonce !== 'string') {
          throw new Error('Invalid native envelope');
        }
        return openReply(reply.message, reply.nonce, nonce, session.peer, session.keys.secretKey);
      } catch (error) {
        if (!(error instanceof NativeError) || error.code === 4) this.disconnect();
        throw error;
      }
    });
    this.tail = result.catch(() => {});
    return result;
  }

  disconnect(): void {
    if (this.session) this.close(this.session, false);
  }

  private async handshake(): Promise<Session> {
    if (this.session) return this.session;
    const port = this.connect();
    const session: Session = { port, clientID: base64(randomNonce()), keys: newKeyPair() };
    this.session = session;
    port.onMessage.addListener((message: unknown) => this.receive(session, message));
    port.onDisconnect.addListener(() => {
      // Read lastError inside the callback to acknowledge Chromium's port error.
      void globalThis.chrome?.runtime.lastError;
      this.close(session, true);
    });

    const nonce = randomNonce();
    const reply = await this.exchange(session, {
      action: 'change-public-keys', publicKey: base64(session.keys.publicKey), nonce: base64(nonce),
      clientID: session.clientID,
    });
    if (reply.success !== 'true' || reply.nonce !== base64(incrementNonceLE(nonce)) || typeof reply.publicKey !== 'string') {
      throw new Error('Invalid key exchange reply');
    }
    const peer = fromBase64(reply.publicKey);
    // Reject X25519 points that yield a publicly computable all-zero shared value.
    // TweetNaCl's box API does not reject these points by itself.
    const shared = nacl.scalarMult(session.keys.secretKey, peer);
    const valid = shared.some(byte => byte !== 0);
    shared.fill(0);
    if (!valid || this.session !== session) throw new Error('Invalid native public key');
    session.peer = peer;
    return session;
  }

  private exchange(session: Session, message: Envelope): Promise<JsonObject> {
    return new Promise((resolve, reject) => {
      // Desktop plaintext errors have no nonce or request ID. Only one exchange can be in flight.
      const timer = setTimeout(() => this.close(session, false), 90_000);
      this.pending = { session, action: message.action, resolve, reject, timer };
      try {
        session.port.postMessage(message);
      } catch {
        this.close(session, false);
      }
    });
  }

  private receive(session: Session, message: unknown): void {
    if (this.session !== session || !isObject(message)) return;
    const action = message.action;
    if (action === 'database-locked' || action === 'database-unlocked') {
      this.onEvent(action);
      return;
    }
    const pending = this.pending;
    if (!pending || pending.session !== session || action !== pending.action) return;
    clearTimeout(pending.timer);
    this.pending = undefined;
    if (typeof message.errorCode === 'string' || typeof message.errorCode === 'number') {
      pending.reject(new NativeError(Number(message.errorCode)));
    } else {
      pending.resolve(message);
    }
  }

  private close(session: Session, portAlreadyClosed: boolean): void {
    if (this.session !== session) return;
    this.session = undefined;
    this.generation++;
    session.keys.secretKey.fill(0);
    const pending = this.pending;
    if (pending?.session === session) {
      clearTimeout(pending.timer);
      this.pending = undefined;
      pending.reject(new Error('Native port disconnected'));
    }
    if (!portAlreadyClosed) session.port.disconnect();
    this.onEvent('disconnected');
  }
}
