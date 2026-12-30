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

import { spawnSync } from 'node:child_process';
import { createHash } from 'node:crypto';
import { chmodSync, cpSync, existsSync, mkdtempSync, readdirSync, readFileSync, rmSync, statSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, relative, resolve, sep } from 'node:path';
import {
  TEST_HOST, clearState, e2eDir, extensionRoot, registerWindowsHost, unregisterWindowsHost, writeState,
} from './state';
import type { RunState } from './state';
import { realSiteEntries } from './realSites';
// @ts-expect-error plain .mjs server without type declarations
import { createServer } from './server.mjs';

const REAL_HOST = 'com.qafl.browser';
const REAL_LEGACY_HOST = 'org.keepassxc.keepassxc_browser';
const TEST_LEGACY_HOST = 'org.qafl.e2e_legacy';

function walk(dir: string): string[] {
  return readdirSync(dir, { withFileTypes: true }).flatMap(entry =>
    entry.isDirectory() ? walk(join(dir, entry.name)) : [join(dir, entry.name)]);
}

function count(text: string, needle: string): number {
  return text.split(needle).length - 1;
}

function extensionIdFor(manifest: { key?: string }): string {
  const key = manifest.key ?? '';
  return createHash('sha256').update(Buffer.from(key, 'base64')).digest('hex')
    .slice(0, 32).replace(/[0-9a-f]/g, digit => String.fromCharCode(97 + Number.parseInt(digit, 16)));
}

function shellQuote(value: string): string {
  return "'" + value.replaceAll("'", "'\\''") + "'";
}

function findOpenssl(): string {
  const candidates = [
    process.env.OPENSSL_PATH,
    'openssl',
    'C:\\msys64\\ucrt64\\bin\\openssl.exe',
    'C:\\Program Files\\Git\\usr\\bin\\openssl.exe',
    'C:\\Program Files\\OpenSSL-Win64\\bin\\openssl.exe',
  ].filter((candidate): candidate is string => !!candidate);
  for (const candidate of candidates) {
    const probe = spawnSync(candidate, ['version'], { encoding: 'utf8' });
    if (probe.status === 0) return candidate;
  }
  throw new Error('openssl not found; set OPENSSL_PATH to generate the e2e certificate');
}

export default async function globalSetup(): Promise<() => Promise<void>> {
  const runDir = mkdtempSync(join(tmpdir(), 'qafl-e2e-'));
  let server: { close: (callback?: (error?: Error) => void) => void } | undefined;
  let cleaned = false;
  const cleanup = async () => {
    if (cleaned) return;
    cleaned = true;
    try {
      if (process.platform === 'win32') unregisterWindowsHost();
    } finally {
      clearState();
      if (server) await new Promise<void>(resolveClose => server?.close(() => resolveClose()));
      if (process.env.QAFL_E2E_KEEP !== '1') rmSync(runDir, { recursive: true, force: true });
    }
  };
  try {
    // Fresh build, then a test copy of dist/ with test-only host names.
    const build = spawnSync(process.execPath, ['scripts/build.mjs'], {
      cwd: extensionRoot, encoding: 'utf8',
    });
    if (build.status !== 0) throw new Error('Extension build failed:\n' + (build.stderr || '') + (build.stdout || ''));

    const extDir = join(runDir, 'extension');
    cpSync(join(extensionRoot, 'dist'), extDir, { recursive: true });

    const jsFiles = walk(extDir).filter(file => file.endsWith('.js'));
    const counts = new Map<string, { host: number; legacy: number }>();
    let replacedHost = 0;
    let replacedLegacy = 0;
    for (const file of jsFiles) {
      const original = readFileSync(file, 'utf8');
      const entry = { host: count(original, REAL_HOST), legacy: count(original, REAL_LEGACY_HOST) };
      counts.set(relative(extDir, file).split(sep).join('/'), entry);
      replacedHost += entry.host;
      replacedLegacy += entry.legacy;
      const replaced = original.replaceAll(REAL_LEGACY_HOST, TEST_LEGACY_HOST).replaceAll(REAL_HOST, TEST_HOST);
      if (replaced !== original) writeFileSync(file, replaced);
    }
    const background = counts.get('background.js');
    if (replacedHost !== 1 || replacedLegacy !== 1 || background?.host !== 1 || background?.legacy !== 1
      || [...counts.entries()].some(([name, entry]) => name !== 'background.js' && (entry.host !== 0 || entry.legacy !== 0))) {
      throw new Error('Unexpected native host name counts in built extension: ' + JSON.stringify([...counts.entries()])
        + ' (expected exactly one of each in background.js and none elsewhere; refusing to risk the real host)');
    }
    for (const file of walk(extDir)) {
      const text = readFileSync(file).toString('latin1');
      if (/com\.qafl\.browser(?!\.e2e)/.test(text) || text.includes(REAL_LEGACY_HOST)) {
        throw new Error('Real native host name still present in test copy: ' + relative(extDir, file));
      }
    }

    // Fixed extension id from the manifest key (added to the test copy only
    // when the built manifest has none; public/manifest.json is never changed).
    const testManifestPath = join(extDir, 'manifest.json');
    const testManifest = JSON.parse(readFileSync(testManifestPath, 'utf8')) as { key?: string };
    if (!testManifest.key) {
      const sourceManifest = JSON.parse(readFileSync(join(extensionRoot, 'public/manifest.json'), 'utf8')) as { key?: string };
      if (!sourceManifest.key) throw new Error('No manifest key available to pin the e2e extension id');
      testManifest.key = sourceManifest.key;
      writeFileSync(testManifestPath, JSON.stringify(testManifest, null, 2) + '\n');
    }
    const extId = extensionIdFor(testManifest);
    if (!extId || extId.length !== 32) throw new Error('Could not derive e2e extension id');

    // Self-signed certificate for the test origins, generated now.
    const openssl = findOpenssl();
    const certPath = join(runDir, 'cert.pem');
    const keyPath = join(runDir, 'key.pem');
    const cert = spawnSync(openssl, [
      'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-days', '2',
      '-keyout', keyPath, '-out', certPath, '-subj', '/CN=login.qafl.test',
      '-addext', 'subjectAltName=DNS:login.qafl.test,DNS:shop.qafl.test,DNS:idp.qafl-auth.test,'
        + 'DNS:*.qafl.test,DNS:*.apple.qafl.test,DNS:*.qafl-auth.test,DNS:*.qafl-login.test',
    ], { encoding: 'utf8' });
    if (cert.status !== 0) throw new Error('Certificate generation failed: ' + (cert.stderr || ''));

    // Fake desktop host: manifest + wrapper (an executable on Windows).
    const hostLog = join(runDir, 'host.log');
    const hostState = join(runDir, 'host-state.json');
    const controlPath = join(runDir, 'control.json');
    // The base vault plus two fake accounts for every site fixture (realSites.ts).
    const baseVault = JSON.parse(readFileSync(resolve(e2eDir, 'fake-host/vault.json'), 'utf8')) as { entries: unknown[] };
    const vaultPath = join(runDir, 'vault.json');
    writeFileSync(vaultPath, JSON.stringify({ ...baseVault, entries: [...baseVault.entries, ...realSiteEntries()] }, null, 2));
    const hostScript = resolve(e2eDir, 'fake-host/host.mjs');
    writeFileSync(hostLog, '');
    writeFileSync(hostState, '{}');
    writeFileSync(controlPath, JSON.stringify({ locked: false, epoch: 1 }) + '\n');
    const wrapperPath = join(runDir, process.platform === 'win32' ? 'fake-host.cmd' : 'fake-host.sh');
    if (process.platform === 'win32') {
      writeFileSync(wrapperPath, [
        '@echo off',
        `set "QAFL_E2E_VAULT=${vaultPath}"`,
        `set "QAFL_E2E_HOST_LOG=${hostLog}"`,
        `set "QAFL_E2E_HOST_STATE=${hostState}"`,
        `set "QAFL_E2E_CONTROL=${controlPath}"`,
        `"${process.execPath}" "${hostScript}"`,
        '',
      ].join('\r\n'));
    } else {
      writeFileSync(wrapperPath, [
        '#!/bin/sh',
        `export QAFL_E2E_VAULT=${shellQuote(vaultPath)}`,
        `export QAFL_E2E_HOST_LOG=${shellQuote(hostLog)}`,
        `export QAFL_E2E_HOST_STATE=${shellQuote(hostState)}`,
        `export QAFL_E2E_CONTROL=${shellQuote(controlPath)}`,
        `exec ${shellQuote(process.execPath)} ${shellQuote(hostScript)}`,
        '',
      ].join('\n'));
      chmodSync(wrapperPath, 0o755);
    }
    const manifestPath = join(runDir, TEST_HOST + '.json');
    writeFileSync(manifestPath, JSON.stringify({
      name: TEST_HOST,
      description: 'Qafl e2e fake desktop (test only)',
      path: wrapperPath,
      type: 'stdio',
      allowed_origins: ['chrome-extension://' + extId + '/'],
    }, null, 2) + '\n');

    // HTTPS site server on an ephemeral loopback port.
    const listening = createServer({
      cert: readFileSync(certPath, 'utf8'),
      key: readFileSync(keyPath, 'utf8'),
      sitesDir: resolve(e2eDir, 'sites'),
      fixturesDir: resolve(e2eDir, 'fixtures'),
    }) as typeof server & { listen(port: number, host: string, callback: () => void): void; address(): { port: number } };
    server = listening;
    const port = await new Promise<number>((resolvePort, rejectPort) => {
      listening.once('error', rejectPort);
      listening.listen(0, '127.0.0.1', () => resolvePort(listening.address().port));
    });

    const state: RunState = { runDir, extDir, extId, port, hostLog, controlPath, vaultPath, wrapperPath, manifestPath };
    writeState(state);
    if (process.platform === 'win32') registerWindowsHost(manifestPath);
    if (!existsSync(wrapperPath) || !statSync(runDir).isDirectory()) throw new Error('e2e run directory missing');
    return cleanup;
  } catch (error) {
    await cleanup();
    throw error;
  }
}
