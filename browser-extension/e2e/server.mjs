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
export function createServer({ cert, key, sitesDir, fixturesDir }) {
  const server = createHttpsServer({ cert, key }, async (request, response) => {
    try {
      const url = new URL(request.url, 'https://localhost');
      if (request.method === 'POST' && url.pathname === '/submit-login') {
        request.resume();
        const host = String(request.headers.host ?? '');
        response.writeHead(302, { location: `https://${host}/welcome.html` });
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
