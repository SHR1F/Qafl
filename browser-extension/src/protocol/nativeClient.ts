// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import nacl from 'tweetnacl';
import { base64, fromBase64, incrementNonceLE, isObject, newKeyPair, openReply, randomNonce, seal } from './crypto';
import type { JsonObject } from './crypto';

export const NATIVE_HOST = 'com.qafl.browser';
export const LEGACY_NATIVE_HOST = 'org.keepassxc.keepassxc_browser';
export type NativeEvent = 'database-locked' | 'database-unlocked' | 'disconnected';
type Envelope = Record<string, string>;
type NativePort = Pick<chrome.runtime.Port, 'postMessage' | 'disconnect' | 'onMessage' | 'onDisconnect'>;

const HANDSHAKE_TIMEOUT_MS = 5_000;
const REQUEST_TIMEOUT_MS = 15_000;
const INTERACTIVE_TIMEOUT_MS = 90_000;
const RECONNECT_BACKOFF_MS = 50;

/** Actions that may wait on a desktop confirmation or unlock dialog. */
const INTERACTIVE_ACTIONS = new Set([
  'associate', 'passkeys-get', 'passkeys-register', 'generate-password', 'set-login', 'delete-entry',
]);

/** Actions valid immediately after change-public-keys without a prior test-associate. */
const RETRYABLE_ON_FRESH_SESSION = new Set([
  'get-databasehash', 'test-associate', 'associate', 'lock-database',
]);

function isHostMissingMessage(message: string | undefined): boolean {
  return /not found|no such native/i.test(message ?? '');
}

const defaultDelay = (ms: number): Promise<void> => new Promise(resolve => setTimeout(resolve, ms));

export interface NativeClientOptions {
  handshakeTimeoutMs?: number;
  requestTimeoutMs?: number;
  interactiveTimeoutMs?: number;
  reconnectBackoffMs?: number;
  delay?: (ms: number) => Promise<void>;
}

export class NativeError extends Error {
  constructor(readonly code: number) {
    super('Desktop error ' + code);
    this.name = 'NativeError';
  }
}

class HostNotFoundError extends Error {
  constructor() {
    super('Specified native messaging host not found');
    this.name = 'HostNotFoundError';
  }
}

interface Session {
  port: NativePort;
  host: string;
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
  private connecting?: Promise<Session>;
  private tail: Promise<unknown> = Promise.resolve();
  private disconnectGeneration = 0;
  private preferredHost = NATIVE_HOST;
  private suppressDisconnectEvent = false;
  private suppressedDisconnect = false;
  private readonly handshakeTimeoutMs: number;
  private readonly requestTimeoutMs: number;
  private readonly interactiveTimeoutMs: number;
  private readonly reconnectBackoffMs: number;
  private readonly delay: (ms: number) => Promise<void>;

  constructor(
    private readonly onEvent: (event: NativeEvent) => void,
    private readonly connect: (host: string) => NativePort = host => chrome.runtime.connectNative(host),
    options: NativeClientOptions = {},
  ) {
    this.handshakeTimeoutMs = options.handshakeTimeoutMs ?? HANDSHAKE_TIMEOUT_MS;
    this.requestTimeoutMs = options.requestTimeoutMs ?? REQUEST_TIMEOUT_MS;
    this.interactiveTimeoutMs = options.interactiveTimeoutMs ?? INTERACTIVE_TIMEOUT_MS;
    this.reconnectBackoffMs = options.reconnectBackoffMs ?? RECONNECT_BACKOFF_MS;
    this.delay = options.delay ?? defaultDelay;
  }

  /** True when a native port has completed key exchange and is ready to reuse. */
  isConnected(): boolean {
    return Boolean(this.session?.peer);
  }

  /**
   * Ensure a single native connection is open and key-exchanged. Concurrent
   * callers share the in-flight handshake so a second host process is never spawned.
   */
  async warm(): Promise<void> {
    try {
      await this.ensureSession();
    } catch (error) {
      if (error instanceof HostNotFoundError) {
        throw new Error('Specified native messaging host not found');
      }
      throw error;
    }
  }

  request(action: string, fields: JsonObject = {}, triggerUnlock = false): Promise<JsonObject> {
    const disconnectGen = this.disconnectGeneration;
    const result = this.tail.then(() => this.performRequest(action, fields, triggerUnlock, disconnectGen));
    this.tail = result.catch(() => {});
    return result;
  }

  disconnect(): void {
    this.disconnectGeneration++;
    this.connecting = undefined;
    this.suppressDisconnectEvent = false;
    this.suppressedDisconnect = false;
    if (this.session) this.close(this.session, false, true);
  }

  private async performRequest(
    action: string, fields: JsonObject, triggerUnlock: boolean, disconnectGen: number,
  ): Promise<JsonObject> {
    const canRetryAfterSend = RETRYABLE_ON_FRESH_SESSION.has(action);
    const timeoutMs = triggerUnlock || INTERACTIVE_ACTIONS.has(action)
      ? this.interactiveTimeoutMs
      : this.requestTimeoutMs;

    for (let attempt = 0; attempt < 2; attempt++) {
      if (disconnectGen !== this.disconnectGeneration) throw new Error('Native session ended');
      let session: Session | undefined;
      let sent = false;
      const mayRetryThisAttempt = attempt === 0;
      try {
        session = await this.ensureSession();
        if (disconnectGen !== this.disconnectGeneration || session !== this.session || !session.peer) {
          throw new Error('Native session ended');
        }
        const nonce = randomNonce();
        const payload: JsonObject = { ...fields, action };
        if (action === 'associate') payload.key = base64(session.keys.publicKey);
        const envelope: Envelope = {
          action,
          message: seal(payload, nonce, session.peer, session.keys.secretKey),
          nonce: base64(nonce),
          clientID: session.clientID,
          ...(triggerUnlock ? { triggerUnlock: 'true' } : {}),
        };
        sent = true;
        this.suppressDisconnectEvent = mayRetryThisAttempt && canRetryAfterSend;
        let reply: JsonObject;
        try {
          reply = await this.exchange(session, envelope, timeoutMs);
        } finally {
          this.suppressDisconnectEvent = false;
        }
        if (typeof reply.message !== 'string' || typeof reply.nonce !== 'string') {
          throw new Error('Invalid native envelope');
        }
        const opened = openReply(reply.message, reply.nonce, nonce, session.peer, session.keys.secretKey);
        this.suppressedDisconnect = false;
        return opened;
      } catch (error) {
        this.suppressDisconnectEvent = false;
        if (error instanceof HostNotFoundError) {
          if (this.suppressedDisconnect) {
            this.suppressedDisconnect = false;
            this.onEvent('disconnected');
          }
          // Already retried with the legacy host inside handshake(); surface as a plain failure.
          throw new Error('Specified native messaging host not found');
        }
        const isSessionResetCode = error instanceof NativeError && (error.code === 3 || error.code === 4);
        const isTransportFailure = !(error instanceof NativeError) || isSessionResetCode;
        const explicitlyDisconnected = disconnectGen !== this.disconnectGeneration;
        const shouldRetry = mayRetryThisAttempt
          && !explicitlyDisconnected
          && isTransportFailure
          && (!sent || canRetryAfterSend);
        if (shouldRetry) {
          if (session && this.session === session) {
            if (session.peer) this.suppressedDisconnect = true;
            this.close(session, false, false);
          } else if (this.session) {
            if (this.session.peer) this.suppressedDisconnect = true;
            this.close(this.session, false, false);
          }
          if (this.reconnectBackoffMs > 0) await this.delay(this.reconnectBackoffMs);
          continue;
        }
        if (isTransportFailure && !explicitlyDisconnected) {
          const hadSuppressed = this.suppressedDisconnect;
          this.suppressedDisconnect = false;
          if (session && this.session === session) this.close(session, false, true);
          else if (this.session) this.close(this.session, false, true);
          else if (hadSuppressed) this.onEvent('disconnected');
        } else {
          this.suppressedDisconnect = false;
        }
        throw error;
      }
    }
    throw new Error('Native request failed');
  }

  private ensureSession(): Promise<Session> {
    if (this.session?.peer) return Promise.resolve(this.session);
    if (this.connecting) return this.connecting;
    const disconnectGen = this.disconnectGeneration;
    const pending: Promise<Session> = this.handshake().then(session => {
      if (this.disconnectGeneration !== disconnectGen || this.session !== session) {
        this.close(session, false, false);
        throw new Error('Native session ended');
      }
      return session;
    }).finally(() => {
      if (this.connecting === pending) this.connecting = undefined;
    });
    this.connecting = pending;
    return pending;
  }

  private async handshake(): Promise<Session> {
    if (this.session?.peer) return this.session;
    const order = this.preferredHost === NATIVE_HOST ? [NATIVE_HOST, LEGACY_NATIVE_HOST] : [LEGACY_NATIVE_HOST, NATIVE_HOST];
    let lastError: unknown;
    for (const host of order) {
      try {
        const session = await this.tryHandshake(host);
        this.preferredHost = host;
        return session;
      } catch (error) {
        lastError = error;
        if (!(error instanceof HostNotFoundError)) throw error;
      }
    }
    throw lastError instanceof HostNotFoundError ? lastError : new Error('Native handshake failed');
  }

  private async tryHandshake(host: string): Promise<Session> {
    let port: NativePort;
    try {
      port = this.connect(host);
    } catch (error) {
      if (error instanceof Error && isHostMissingMessage(error.message)) {
        throw new HostNotFoundError();
      }
      throw error;
    }
    const session: Session = { port, host, clientID: base64(randomNonce()), keys: newKeyPair() };
    let firstReply = false;
    let disconnected = false;
    let disconnectError: Error | undefined;
    const onDisconnect = () => {
      // Read lastError inside the callback to acknowledge Chromium's port error.
      const lastError = (globalThis.chrome?.runtime as { lastError?: { message?: string } } | undefined)?.lastError;
      disconnected = true;
      const missing = !firstReply && isHostMissingMessage(lastError?.message);
      disconnectError = missing ? new HostNotFoundError() : new Error('Native port disconnected');
      const established = Boolean(session.peer);
      if (established && this.suppressDisconnectEvent) this.suppressedDisconnect = true;
      const emit = established && !this.suppressDisconnectEvent;
      this.close(session, true, emit, disconnectError);
    };
    this.session = session;
    port.onMessage.addListener((message: unknown) => {
      firstReply = true;
      this.receive(session, message);
    });
    port.onDisconnect.addListener(onDisconnect);
    if (disconnected) {
      this.close(session, true, false, disconnectError);
      throw disconnectError ?? new Error('Native port disconnected');
    }

    const nonce = randomNonce();
    let reply: JsonObject;
    try {
      reply = await this.exchange(session, {
        action: 'change-public-keys',
        publicKey: base64(session.keys.publicKey),
        nonce: base64(nonce),
        clientID: session.clientID,
      }, this.handshakeTimeoutMs);
    } catch (error) {
      this.close(session, disconnected, false);
      throw error;
    }
    if (reply.success !== 'true' || reply.nonce !== base64(incrementNonceLE(nonce)) || typeof reply.publicKey !== 'string') {
      this.close(session, false, false);
      throw new Error('Invalid key exchange reply');
    }
    const peer = fromBase64(reply.publicKey);
    // Reject X25519 points that yield a publicly computable all-zero shared value.
    // TweetNaCl's box API does not reject these points by itself.
    const shared = nacl.scalarMult(session.keys.secretKey, peer);
    const valid = shared.some(byte => byte !== 0);
    shared.fill(0);
    if (!valid || this.session !== session) {
      this.close(session, false, false);
      throw new Error('Invalid native public key');
    }
    session.peer = peer;
    return session;
  }

  private exchange(session: Session, message: Envelope, timeoutMs: number): Promise<JsonObject> {
    if (this.session !== session) {
      return Promise.reject(new Error('Native port disconnected'));
    }
    return new Promise((resolve, reject) => {
      let settled = false;
      let timer: ReturnType<typeof setTimeout> | undefined;
      const finish = (cb: () => void): void => {
        if (settled) return;
        settled = true;
        if (timer !== undefined) clearTimeout(timer);
        if (this.pending?.session === session && this.pending.reject === fail) {
          this.pending = undefined;
        }
        cb();
      };
      const succeed = (value: JsonObject): void => finish(() => resolve(value));
      const fail = (error: Error): void => finish(() => reject(error));
      // Desktop plaintext errors have no nonce or request ID. Only one exchange can be in flight.
      timer = setTimeout(() => {
        const error = new Error('Native request timed out');
        const established = Boolean(session.peer);
        if (established && this.suppressDisconnectEvent) this.suppressedDisconnect = true;
        this.close(session, false, established && !this.suppressDisconnectEvent, error);
        fail(error);
      }, timeoutMs);
      this.pending = { session, action: message.action, resolve: succeed, reject: fail, timer };
      try {
        session.port.postMessage(message);
      } catch (err) {
        const error = err instanceof Error ? err : new Error('Native port disconnected');
        const established = Boolean(session.peer);
        if (established && this.suppressDisconnectEvent) this.suppressedDisconnect = true;
        this.close(session, false, established && !this.suppressDisconnectEvent, error);
        fail(error);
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

  private close(
    session: Session,
    portAlreadyClosed: boolean,
    emitEvent: boolean,
    error: Error = new Error('Native port disconnected'),
  ): void {
    const wasCurrent = this.session === session;
    if (wasCurrent) this.session = undefined;
    session.keys.secretKey.fill(0);
    const pending = this.pending;
    if (pending?.session === session) {
      clearTimeout(pending.timer);
      this.pending = undefined;
      pending.reject(error);
    }
    if (!wasCurrent) return;
    if (!portAlreadyClosed) {
      try {
        session.port.disconnect();
      } catch {
        // Port was already closed by the browser.
      }
    }
    if (emitEvent) {
      this.suppressedDisconnect = false;
      this.onEvent('disconnected');
    }
  }
}
