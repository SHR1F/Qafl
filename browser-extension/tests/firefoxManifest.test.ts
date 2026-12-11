import { describe, expect, it } from 'vitest';
// The build script is plain ESM; there are no published types for it.
// @ts-ignore -- untyped .mjs module, shapes asserted at runtime
import { chromiumManifest, firefoxManifest } from '../scripts/build.mjs';

const chromium = {
  manifest_version: 3,
  name: 'Qafl Browser',
  version: '2.0.0',
  key: 'MIIBIjANBgkqhkiG9w0BAQEFAAOCAQ8AMIIBCgKCAQEAsg==',
  permissions: ['nativeMessaging', 'storage', 'offscreen', 'clipboardWrite'],
  web_accessible_resources: [{
    resources: ['menu.html', 'menu.js', 'prompt.html', 'prompt.js'],
    matches: ['https://*/*'],
    use_dynamic_url: true,
  }],
  background: { service_worker: 'background.js', type: 'module' },
  commands: { 'fill-login': { description: 'Fill' } },
};

describe('firefoxManifest', () => {
  it('produces the Firefox shape from the spec', () => {
    const result = firefoxManifest(chromium);
    expect(result.background).toEqual({ scripts: ['background.js'] });
    expect(result.background.service_worker).toBeUndefined();
    expect(result.browser_specific_settings).toEqual({
      gecko: { id: 'browser@qafl.app', strict_min_version: '128.0' },
    });
    expect(result.key).toBeUndefined();
    expect(result.permissions).toEqual(['nativeMessaging', 'storage', 'clipboardWrite']);
    expect(result.web_accessible_resources[0].use_dynamic_url).toBeUndefined();
    expect(result.web_accessible_resources[0].resources).toEqual([
      'menu.html', 'menu.js', 'prompt.html', 'prompt.js',
    ]);
    expect(result.version).toBe('2.0.0');
    expect(result.commands).toEqual(chromium.commands);
  });

  it('is pure: the Chromium manifest is not mutated', () => {
    const before = JSON.parse(JSON.stringify(chromium));
    firefoxManifest(chromium);
    expect(chromium).toEqual(before);
    expect(chromium.permissions).toContain('offscreen');
    expect(chromium.background.service_worker).toBe('background.js');
  });

  it('tolerates manifests without permissions or resources', () => {
    const result = firefoxManifest({ manifest_version: 3, background: { service_worker: 'x.js' } });
    expect(result.background).toEqual({ scripts: ['background.js'] });
    expect(result.permissions).toBeUndefined();
  });
});

describe('chromiumManifest', () => {
  it('limits web-accessible resources to files actually built', () => {
    const available = new Set(['menu.html', 'menu.js']);
    const result = chromiumManifest(chromium, available);
    expect(result.web_accessible_resources[0].resources).toEqual(['menu.html', 'menu.js']);
    expect(result.web_accessible_resources[0].use_dynamic_url).toBe(true);
    expect(result.key).toBe(chromium.key);
    expect(chromium.web_accessible_resources[0].resources).toHaveLength(4);
  });
});
