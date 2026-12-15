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

import { describe, expect, it } from 'vitest';
import { openableUrl } from '../src/shared/url';

describe('openableUrl: which item addresses may be opened or linked', () => {
  it('opens web addresses, adding https to a bare host', () => {
    expect(openableUrl('https://example.com/login')).toBe('https://example.com/login');
    expect(openableUrl('http://intranet.example/')).toBe('http://intranet.example/');
    expect(openableUrl('example.com')).toBe('https://example.com/');
    expect(openableUrl('  example.com/path  ')).toBe('https://example.com/path');
    expect(openableUrl('example.com:8443/app')).toBe('https://example.com:8443/app');
    expect(openableUrl('localhost:3000')).toBe('https://localhost:3000/');
  });

  it('never opens script, data, file or other schemes', () => {
    for (const raw of [
      'javascript:alert(1)', 'JavaScript:alert(1)', 'data:text/html,<b>x</b>', 'file:///etc/passwd',
      'mailto:a@example.com', 'chrome://settings', 'vbscript:msgbox', 'about:blank', 'ftp://example.com/',
    ]) {
      expect(openableUrl(raw), raw).toBeUndefined();
    }
  });

  it('never opens an address with a user name or password in it, or nothing at all', () => {
    expect(openableUrl('https://user:pass@example.com/')).toBeUndefined();
    expect(openableUrl('https://user@example.com/')).toBeUndefined();
    expect(openableUrl('')).toBeUndefined();
    expect(openableUrl('   ')).toBeUndefined();
  });
});
