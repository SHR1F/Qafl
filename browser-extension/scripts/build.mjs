import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { cp, mkdir, readFile, readdir, stat } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const dist = resolve(root, 'dist');
const expectedId = 'gdnodhclpbldnmepjfikjbghfkcnkpnn';
const manifestPath = resolve(root, 'public/manifest.json');
const manifest = JSON.parse(await readFile(manifestPath, 'utf8'));
const derivedId = createHash('sha256').update(Buffer.from(manifest.key, 'base64')).digest('hex')
  .slice(0, 32).replace(/[0-9a-f]/g, digit => String.fromCharCode(97 + Number.parseInt(digit, 16)));
if (derivedId !== expectedId) throw new Error('Unexpected Chromium ID ' + derivedId);
const war = manifest.web_accessible_resources?.[0];
if (!war || war.use_dynamic_url !== true || !war.resources?.includes('menu.html')) {
  throw new Error('Unexpected web-accessible resources');
}

await mkdir(dist, { recursive: true });
const require = createRequire(import.meta.url);
const requireFromEsbuild = createRequire(require.resolve('esbuild/package.json'));
const binaryName = process.platform === 'win32' ? 'esbuild.exe' : 'bin/esbuild';
const esbuild = process.env.ESBUILD_BINARY_PATH
  || requireFromEsbuild.resolve('@esbuild/' + process.platform + '-' + process.arch + '/' + binaryName);
const entries = [
  ['src/background/serviceWorker.ts', 'background.js', 'esm'],
  ['src/background/offscreen.ts', 'offscreen.js', 'esm'],
  ['src/content/contentScript.ts', 'content.js', 'iife'],
  ['src/content/passkeysMain.ts', 'passkeys-main.js', 'iife'],
  ['src/popup/popup.ts', 'popup.js', 'esm'],
  ['src/options/options.ts', 'options.js', 'esm'],
  ['src/inline/menu.ts', 'menu.js', 'esm'],
];
const copies = [
  ['public/manifest.json', 'manifest.json'],
  ['src/popup/popup.html', 'popup.html'], ['src/popup/popup.css', 'popup.css'],
  ['src/options/options.html', 'options.html'], ['src/options/options.css', 'options.css'],
  ['src/inline/menu.html', 'menu.html'], ['src/inline/menu.css', 'menu.css'],
  ['src/background/offscreen.html', 'offscreen.html'],
  ['src/shared/tokens.css', 'tokens.css'], ['src/shared/ui.css', 'ui.css'],
  ['public/icons', 'icons'], ['public/fonts', 'fonts'],
];

// Inherited streams also work in managed Windows shells that restrict child-process pipes.
for (const [input, output, format] of entries) {
  const result = spawnSync(esbuild, [
    input, '--outfile=' + resolve(dist, output), '--bundle', '--format=' + format,
    '--platform=browser', '--target=chrome111', '--legal-comments=eof', '--loader:.css=text', '--log-level=warning',
  ], { cwd: root, stdio: 'inherit' });
  if (result.error) throw result.error;
  if (result.status !== 0) throw new Error('esbuild failed for ' + input);
}
await Promise.all(copies.map(([input, output]) => cp(resolve(root, input), resolve(dist, output), { recursive: true })));

const iconFiles = ['qafl', 'qafl-locked', 'qafl-disconnected'].flatMap(name =>
  [16, 32, 48, 128].map(size => 'icons/' + name + '-' + size + '.png'));
const fonts = (await readdir(resolve(root, 'public/fonts'))).map(name => 'fonts/' + name);
const files = [...entries.map(([, output]) => output), ...copies.map(([, output]) => output)
  .filter(output => !['icons', 'fonts'].includes(output)), ...iconFiles, ...fonts];
for (const file of files) {
  const result = await stat(resolve(dist, file));
  if (!result.isFile() || !result.size) throw new Error('Missing build file ' + file);
}
console.log('Chromium extension ID ' + derivedId);
console.log('Verified ' + files.length + ' files (' + entries.length + ' JavaScript bundles, '
  + iconFiles.length + ' PNG icons) in dist/.');
