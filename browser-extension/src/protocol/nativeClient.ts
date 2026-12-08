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
  private tail: Promise<unknown> = Promise.resolve();
  private generation = 0;
  private preferredHost = NATIVE_HOST;

  constructor(
    private readonly onEvent: (event: NativeEvent) => void,
    private readonly connect: (host: string) => NativePort = host => chrome.runtime.connectNative(host),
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
        if (error instanceof HostNotFoundError) {
          // Already retried with the legacy host inside handshake(); surface as a plain failure.
        } else if (!(error instanceof NativeError) || error.code === 4) this.disconnect();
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
        if (this.session) this.close(this.session, false);
      }
    }
    throw lastError instanceof HostNotFoundError ? new Error('Specified native messaging host not found') : lastError;
  }

  private async tryHandshake(host: string): Promise<Session> {
    const port = this.connect(host);
    const session: Session = { port, host, clientID: base64(randomNonce()), keys: newKeyPair() };
    let firstReply = false;
    let disconnected = false;
    let rejectPending: ((error: Error) => void) | undefined;
    const onDisconnect = () => {
      // Read lastError inside the callback to acknowledge Chromium's port error.
      const lastError = (globalThis.chrome?.runtime as { lastError?: { message?: string } } | undefined)?.lastError;
      disconnected = true;
      const missing = !firstReply && /not found/i.test(lastError?.message ?? '');
      if (missing) {
        // Fail the pending handshake immediately so the caller can fall back
        // without waiting for the exchange timer.
        session.keys.secretKey.fill(0);
        rejectPending?.(new HostNotFoundError());
        return;
      }
      this.close(session, true);
    };
    this.session = session;
    port.onMessage.addListener((message: unknown) => {
      firstReply = true;
      this.receive(session, message);
    });
    port.onDisconnect.addListener(onDisconnect);
    if (disconnected) throw new HostNotFoundError();

    const nonce = randomNonce();
    const exchangePromise = new Promise<JsonObject>((resolve, reject) => {
      rejectPending = reject;
      const timer = setTimeout(() => this.close(session, false), 90_000);
      this.pending = { session, action: 'change-public-keys', resolve, reject, timer };
    });
    try {
      port.postMessage({
        action: 'change-public-keys', publicKey: base64(session.keys.publicKey),
        nonce: base64(nonce), clientID: session.clientID,
      });
    } catch {
      this.close(session, false);
    }
    let reply: JsonObject;
    try {
      reply = await exchangePromise;
    } catch (error) {
      if (error instanceof HostNotFoundError
        || error instanceof Error && error.message === 'Native port disconnected') {
        throw new HostNotFoundError();
      }
      throw error;
    }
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
