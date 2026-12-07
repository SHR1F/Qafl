import { base64, isObject, newKeyPair } from '../protocol/crypto';
import { NativeClient, NativeError } from '../protocol/nativeClient';
import type { NativeEvent } from '../protocol/nativeClient';
import type { Connection, Login, Pairing } from '../shared/messages';

export class Vault {
  connection: Connection = 'disconnected';
  pairing?: Pairing;
  private epoch = 0;
  private cancellation = 0;
  private client: NativeClient;
  private tail: Promise<unknown> = Promise.resolve();

  constructor(
    private readonly changed: (invalidate: boolean) => void,
    private readonly persist: (pairing?: Pairing) => Promise<void>,
    createClient = (onEvent: (event: NativeEvent) => void) => new NativeClient(onEvent),
  ) {
    this.client = createClient(event => {
      if (event === 'database-unlocked') {
        // A database switch uses the same notification. Revalidate the pairing for the new vault.
        this.invalidate('unpaired');
        void this.refresh().catch(() => {});
      } else {
        this.invalidate(event === 'database-locked' ? 'locked' : 'disconnected');
      }
    });
  }

  refresh(unlock = false) {
    return this.run(async () => {
      if (this.pairing || unlock) {
        await this.verify(unlock);
      } else {
        await this.client.request('get-databasehash');
        this.setConnection('unpaired');
      }
    });
  }

  pair() {
    return this.run(async () => {
      await this.client.request('get-databasehash', {}, true);
      const keys = newKeyPair();
      keys.secretKey.fill(0);
      const idKey = base64(keys.publicKey);
      const epoch = this.epoch;
      const reply = await this.client.request('associate', { idKey }, true);
      this.assertEpoch(epoch);
      if (typeof reply.id !== 'string' || !reply.id || typeof reply.hash !== 'string' || !reply.hash) {
        throw new Error('Invalid association');
      }
      const pairing = { id: reply.id, idKey, dbHash: reply.hash, vaultName: reply.id };
      await this.persist(pairing);
      this.pairing = pairing;
      this.assertEpoch(epoch);
      this.setConnection('connected');
    });
  }

  forget() {
    // Cut off pending responses before waiting for storage.
    this.cancellation++;
    this.invalidate('disconnected');
    this.client.disconnect();
    return this.run(async () => {
      await this.persist();
      this.pairing = undefined;
      this.changed(true);
    });
  }

  lock() {
    return this.run(async () => {
      await this.ensureReady();
      await this.client.request('lock-database');
      this.invalidate('locked');
    });
  }

  logins(url: string): Promise<Login[]> {
    return this.run(async () => {
      try {
        const reply = await this.associated('get-logins', { url, httpAuth: 'false', keys: this.keys() });
        if (!Array.isArray(reply.entries)) throw new Error('Invalid login list');
        return reply.entries.flatMap(entry => {
          if (!isObject(entry) || typeof entry.uuid !== 'string' || !entry.uuid
            || typeof entry.login !== 'string' || typeof entry.password !== 'string') return [];
          return [{
            uuid: entry.uuid,
            title: typeof entry.name === 'string' && entry.name ? entry.name : entry.login,
            username: entry.login,
            password: entry.password,
            hasOtp: typeof entry.totp === 'string' && entry.totp.length > 0,
            expired: entry.expired === 'true' || entry.expired === true,
            skipAutoSubmit: entry.skipAutoSubmit === 'true' || entry.skipAutoSubmit === true,
          }];
        });
      } catch (error) {
        if (error instanceof NativeError && error.code === 15) return [];
        throw error;
      }
    });
  }

  otp(uuid: string) {
    return this.run(async () => {
      const reply = await this.associated('get-totp', { uuid });
      if (typeof reply.totp !== 'string' || !reply.totp) throw new Error('2FA unavailable');
      return reply.totp;
    });
  }

  save(url: string, username: string, password: string, uuid?: string) {
    return this.run(async () => {
      const reply = await this.associated('set-login', {
        url, login: username, password, id: this.pairing?.id, uuid, downloadFavicon: 'false',
      });
      if (reply.error !== 'success') throw new Error('Desktop could not save login');
    });
  }

  passkey(action: 'passkeys-get' | 'passkeys-register', origin: string, publicKey: Record<string, unknown>) {
    return this.run(async () => {
      const reply = await this.associated(action, { origin, publicKey, keys: this.keys() });
      if (!isObject(reply.response) || reply.response.type !== 'public-key') return null;
      return reply.response;
    });
  }

  private keys() {
    return this.pairing ? [{ id: this.pairing.id, key: this.pairing.idKey }] : [];
  }

  private async verify(unlock: boolean) {
    if (unlock) await this.client.request('get-databasehash', {}, true);
    const pairing = this.pairing;
    if (!pairing) {
      this.setConnection('unpaired');
      return;
    }
    const epoch = this.epoch;
    const result = await this.client.request('test-associate', { id: pairing.id, key: pairing.idKey });
    this.assertEpoch(epoch);
    if (result.id !== pairing.id || typeof result.hash !== 'string' || !result.hash) {
      throw new NativeError(8);
    }
    if (result.hash !== pairing.dbHash) {
      const updated = { ...pairing, dbHash: result.hash };
      await this.persist(updated);
      this.pairing = updated;
      this.assertEpoch(epoch);
    }
    this.setConnection('connected');
  }

  private async ensureReady() {
    if (this.connection === 'locked') throw new NativeError(1);
    if (!this.pairing) throw new NativeError(8);
    if (this.connection !== 'connected') await this.verify(false);
  }

  private async associated(action: string, fields: Record<string, unknown>) {
    await this.ensureReady();
    const epoch = this.epoch;
    const reply = await this.client.request(action, fields);
    this.assertEpoch(epoch);
    return reply;
  }

  private assertEpoch(epoch: number) {
    if (epoch !== this.epoch) throw new Error('Vault changed during request');
  }

  private run<T>(operation: () => Promise<T>): Promise<T> {
    const cancellation = this.cancellation;
    const pending = this.tail.then(() => {
      if (cancellation !== this.cancellation) throw new Error('Connection was reset');
      return operation();
    }).catch((error: unknown) => {
      if (error instanceof NativeError && error.code === 1) this.invalidate('locked');
      if (error instanceof NativeError && error.code === 8) {
        this.invalidate('unpaired');
      }
      throw error;
    });
    this.tail = pending.catch(() => {});
    return pending;
  }

  private setConnection(connection: Connection) {
    if (this.connection === connection) return;
    this.connection = connection;
    this.changed(false);
  }

  private invalidate(connection: Connection) {
    this.epoch++;
    this.connection = connection;
    this.changed(true);
  }
}
