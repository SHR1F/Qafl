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

import { execFileSync } from 'node:child_process';
import { existsSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

export const e2eDir = dirname(fileURLToPath(import.meta.url));
export const extensionRoot = resolve(e2eDir, '..');
/** The only native-messaging name these tests ever register. */
export const TEST_HOST = 'com.qafl.browser.e2e';
export const WINDOWS_KEY = 'HKCU\\Software\\Chromium\\NativeMessagingHosts\\' + TEST_HOST;
const stateFile = resolve(e2eDir, '.e2e-state.json');

export interface RunState {
  runDir: string;
  extDir: string;
  extId: string;
  port: number;
  hostLog: string;
  controlPath: string;
  vaultPath: string;
  wrapperPath: string;
  manifestPath: string;
}

export function readState(): RunState {
  return JSON.parse(readFileSync(stateFile, 'utf8')) as RunState;
}

export function writeState(state: RunState): void {
  writeFileSync(stateFile, JSON.stringify(state, null, 2) + '\n');
}

export function clearState(): void {
  rmSync(stateFile, { force: true });
}

export function windowsHostRegistered(): boolean {
  try {
    execFileSync('reg.exe', ['query', WINDOWS_KEY], { stdio: 'pipe' });
    return true;
  } catch {
    return false;
  }
}

/** Registers only the e2e host name; refuses to overwrite an existing value. */
export function registerWindowsHost(manifestPath: string): void {
  if (windowsHostRegistered()) {
    throw new Error('Refusing to run: ' + WINDOWS_KEY + ' already exists (remove the stale e2e registration first)');
  }
  execFileSync('reg.exe', ['add', WINDOWS_KEY, '/ve', '/t', 'REG_SZ', '/d', manifestPath, '/f'], { stdio: 'pipe' });
}

export function unregisterWindowsHost(): void {
  if (process.platform !== 'win32' || !windowsHostRegistered()) return;
  execFileSync('reg.exe', ['delete', WINDOWS_KEY, '/f'], { stdio: 'pipe' });
}

export function stateFileExists(): boolean {
  return existsSync(stateFile);
}
