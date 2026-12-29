import { createHash } from 'node:crypto';
import { spawnSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { cp, mkdir, readFile, stat, writeFile } from 'node:fs/promises';
import { createRequire } from 'node:module';
import { dirname, resolve } from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';

const root = dirname(dirname(fileURLToPath(import.meta.url)));
const expectedId = 'gdnodhclpbldnmepjfikjbghfkcnkpnn';

export const FIREFOX_ADDON_ID = 'browser@qafl.app';

/**
 * Firefox manifest derived from the Chromium one: background.scripts
 * instead of a service worker, the gecko add-on id, no `key` (Firefox has
 * no Chromium extension id), no `offscreen` permission, and no
 * `use_dynamic_url` (a Chromium-only web-accessible-resources option).
 * Pure: the input manifest is not mutated.
 */
export function firefoxManifest(manifest) {
  const clone = JSON.parse(JSON.stringify(manifest));
  delete clone.key;
  clone.background = { scripts: ['background.js'] };
  clone.browser_specific_settings = {
    gecko: { id: FIREFOX_ADDON_ID, strict_min_version: '128.0' },
  };
  if (Array.isArray(clone.permissions)) {
    clone.permissions = clone.permissions.filter(permission => permission !== 'offscreen');
  }
  for (const entry of clone.web_accessible_resources ?? []) {
    delete entry.use_dynamic_url;
  }
  return clone;
}

/**
 * Chromium manifest for this build: web-accessible resources are limited
 * to the files actually built (the prompt iframe lands with its own
 * worker; until its files exist they stay out of the built manifest).
 * Pure: the input manifest is not mutated.
 */
export function chromiumManifest(manifest, availableResources) {
  const clone = JSON.parse(JSON.stringify(manifest));
  for (const entry of clone.web_accessible_resources ?? []) {
    if (Array.isArray(entry.resources)) {
      entry.resources = entry.resources.filter(resource => availableResources.has(resource));
    }
  }
  return clone;
}

async function main() {
  const targetArg = process.argv.find(arg => arg.startsWith('--target='));
  const target = targetArg ? targetArg.slice('--target='.length) : 'chromium';
  if (target !== 'chromium' && target !== 'firefox') throw new Error('Unknown build target ' + target);
  const firefox = target === 'firefox';
  const dist = resolve(root, firefox ? 'dist-firefox' : 'dist');

  const manifestPath = resolve(root, 'public/manifest.json');
  const manifest = JSON.parse(await readFile(manifestPath, 'utf8'));

  if (!firefox) {
    const derivedId = createHash('sha256').update(Buffer.from(manifest.key, 'base64')).digest('hex')
      .slice(0, 32).replace(/[0-9a-f]/g, digit => String.fromCharCode(97 + Number.parseInt(digit, 16)));
    if (derivedId !== expectedId) throw new Error('Unexpected Chromium ID ' + derivedId);
    const war = manifest.web_accessible_resources?.[0];
    if (!war || war.use_dynamic_url !== true || !war.resources?.includes('menu.html')) {
      throw new Error('Unexpected web-accessible resources');
    }
  }

  await mkdir(dist, { recursive: true });
  const require = createRequire(import.meta.url);
  const requireFromEsbuild = createRequire(require.resolve('esbuild/package.json'));
  const binaryName = process.platform === 'win32' ? 'esbuild.exe' : 'bin/esbuild';
  const esbuild = process.env.ESBUILD_BINARY_PATH
    || requireFromEsbuild.resolve('@esbuild/' + process.platform + '-' + process.arch + '/' + binaryName);
  const entries = [
    ['src/background/serviceWorker.ts', 'background.js', 'esm'],
    ['src/content/contentScript.ts', 'content.js', 'iife'],
    ['src/content/passkeysMain.ts', 'passkeys-main.js', 'iife'],
    ['src/popup/popup.ts', 'popup.js', 'esm'],
    ['src/options/options.ts', 'options.js', 'esm'],
    ['src/inline/menu.ts', 'menu.js', 'esm'],
  ];
  if (existsSync(resolve(root, 'src/prompt/prompt.ts'))) {
    entries.push(['src/prompt/prompt.ts', 'prompt.js', 'esm']);
  }
  if (!firefox) {
    entries.push(['src/background/offscreen.ts', 'offscreen.js', 'esm']);
  }
  const folders = new Set(['icons', 'fonts']);
  const copies = [
    ['src/popup/popup.html', 'popup.html'], ['src/popup/popup.css', 'popup.css'],
    ['src/options/options.html', 'options.html'], ['src/options/options.css', 'options.css'],
    ['src/inline/menu.html', 'menu.html'], ['src/inline/menu.css', 'menu.css'],
    ['src/shared/tokens.css', 'tokens.css'], ['src/shared/ui.css', 'ui.css'],
    ['public/icons', 'icons'], ['public/fonts', 'fonts'],
  ];
  if (existsSync(resolve(root, 'src/prompt/prompt.html'))) {
    copies.push(['src/prompt/prompt.html', 'prompt.html']);
  }
  if (existsSync(resolve(root, 'src/prompt/prompt.css'))) {
    copies.push(['src/prompt/prompt.css', 'prompt.css']);
  }
  if (!firefox) {
    copies.push(['src/background/offscreen.html', 'offscreen.html']);
  }

  // Inherited streams also work in managed Windows shells that restrict child-process pipes.
  for (const [input, output, format] of entries) {
    const result = spawnSync(esbuild, [
      input, '--outfile=' + resolve(dist, output), '--bundle', '--format=' + format,
      '--platform=browser', '--target=' + (firefox ? 'firefox128' : 'chrome111'), '--legal-comments=eof', '--loader:.css=text', '--log-level=warning',
    ], { cwd: root, stdio: 'inherit' });
    if (result.error) throw result.error;
    if (result.status !== 0) throw new Error('esbuild failed for ' + input);
  }
  await Promise.all(copies.map(([input, output]) => cp(resolve(root, input), resolve(dist, output), { recursive: true })));

  const builtFiles = new Set([
    ...entries.map(([, output]) => output),
    ...copies.map(([, output]) => output).filter(output => !folders.has(output)),
  ]);
  const outputManifest = chromiumManifest(firefox ? firefoxManifest(manifest) : manifest, builtFiles);
  if (firefox) {
    if (outputManifest.background?.service_worker || outputManifest.key
      || outputManifest.browser_specific_settings?.gecko?.id !== FIREFOX_ADDON_ID
      || (outputManifest.permissions ?? []).includes('offscreen')) {
      throw new Error('Unexpected Firefox manifest');
    }
  }
  await writeFile(resolve(dist, 'manifest.json'), JSON.stringify(outputManifest, null, 2) + '\n', 'utf8');

  const iconFiles = ['qafl', 'qafl-locked', 'qafl-disconnected'].flatMap(name =>
    [16, 32, 48, 128].map(size => 'icons/' + name + '-' + size + '.png'));
  const tokens = await readFile(resolve(root, 'src/shared/tokens.css'), 'utf8');
  const fontFiles = [...tokens.matchAll(/url\("(fonts\/[^"]+)"\)/g)].map(match => match[1]);
  const files = ['manifest.json', ...entries.map(([, output]) => output), ...copies.map(([, output]) => output)
    .filter(output => !folders.has(output)), ...iconFiles, ...fontFiles];
  for (const file of files) {
    const result = await stat(resolve(dist, file));
    if (!result.isFile() || !result.size) throw new Error('Missing build file ' + file);
  }
  console.log((firefox ? 'Firefox' : 'Chromium') + ' extension built in ' + (firefox ? 'dist-firefox/' : 'dist/') + '.');
  console.log('Verified ' + files.length + ' files (' + entries.length + ' JavaScript bundles, '
    + iconFiles.length + ' PNG icons, ' + fontFiles.length + ' fonts).');
}

if (process.argv[1] && import.meta.url === pathToFileURL(process.argv[1]).href) {
  await main();
}
