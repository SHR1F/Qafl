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

import { createServer as createHttpsServer } from 'node:https';
import { readFile } from 'node:fs/promises';
import { extname, resolve, sep } from 'node:path';

/**
 * HTTPS server for the e2e sites. One server serves every test host;
 * Chromium's --host-resolver-rules maps the *.qafl.test names to 127.0.0.1,
 * so each host is a real distinct origin. The navigation-success login
 * POSTs here and is redirected to /welcome.html.
 */
function readFormBody(request, maxBytes = 4096) {
  return new Promise(resolveBody => {
    const chunks = [];
    let size = 0;
    request.on('data', chunk => {
      size += chunk.length;
      if (size <= maxBytes) chunks.push(chunk);
    });
    request.on('end', () => resolveBody(new URLSearchParams(Buffer.concat(chunks).toString('utf8'))));
    request.on('error', () => resolveBody(new URLSearchParams()));
  });
}

const VALID_TEST_PASSWORDS = {
  'alice@qafl.test': 'e2e-login-password-1',
  'shefo.work@qafl.test': 'e2e-accounts-work-1',
  'shefo.home@qafl.test': 'e2e-accounts-home-1',
};

export function createServer({ cert, key, sitesDir, fixturesDir }) {
  const server = createHttpsServer({ cert, key }, async (request, response) => {
    try {
      const url = new URL(request.url, 'https://localhost');
      const host = String(request.headers.host ?? '');
      if (request.method === 'POST' && url.pathname === '/submit-login') {
        request.resume();
        response.writeHead(302, { location: `https://${host}/welcome.html` });
        response.end();
        return;
      }
      if (request.method === 'POST' && url.pathname === '/fixtures/autosignin/02-nav-password.html') {
        const form = await readFormBody(request);
        const email = (form.get('email') ?? '').trim();
        response.writeHead(303, {
          location: `https://${host}/fixtures/autosignin/02-nav-password.html?email=${encodeURIComponent(email)}`,
        });
        response.end();
        return;
      }
      if (request.method === 'POST' && url.pathname === '/fixtures/autosignin/02-nav-complete') {
        const form = await readFormBody(request);
        const email = (form.get('email') ?? '').trim().toLowerCase();
        const password = form.get('password') ?? '';
        const ok = VALID_TEST_PASSWORDS[email] !== undefined && VALID_TEST_PASSWORDS[email] === password;
        const target = ok
          ? `https://${host}/fixtures/autosignin/welcome.html?account=${encodeURIComponent(email)}`
          : `https://${host}/fixtures/autosignin/02-nav-password.html?email=${encodeURIComponent(email)}&error=1`;
        response.writeHead(303, { location: target });
        response.end();
        return;
      }
      if (request.method !== 'GET' && request.method !== 'HEAD') {
        response.writeHead(405);
        response.end();
        return;
      }
      // /fixtures/... is the real-world fill corpus (e2e/fixtures, with its
      // vendored framework builds); everything else is e2e/sites.
      const inFixtures = !!fixturesDir && url.pathname.startsWith('/fixtures/');
      const baseDir = inFixtures ? fixturesDir : sitesDir;
      const relative = inFixtures ? url.pathname.slice('/fixtures/'.length)
        : url.pathname === '/' ? 'login.html' : url.pathname.slice(1);
      const file = resolve(baseDir, relative);
      if (!file.startsWith(resolve(baseDir) + sep)) {
        response.writeHead(403);
        response.end();
        return;
      }
      const address = server.address();
      const port = address && typeof address === 'object' ? String(address.port) : '';
      const raw = await readFile(file);
      const body = extname(file) === '.html'
        ? Buffer.from(raw.toString('utf8').replaceAll('{{PORT}}', port), 'utf8') : raw;
      const types = {
        '.html': 'text/html; charset=utf-8', '.js': 'text/javascript; charset=utf-8', '.css': 'text/css; charset=utf-8',
      };
      response.writeHead(200, {
        'content-type': types[extname(file)] ?? 'application/octet-stream',
        'cache-control': 'no-store',
        ...(extname(file) === '.html' ? { 'x-qafl-e2e-host': String(request.headers.host ?? '') } : {}),
      });
      response.end(request.method === 'HEAD' ? undefined : body);
    } catch {
      response.writeHead(404);
      response.end('not found');
    }
  });
  return server;
}
