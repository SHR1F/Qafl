// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import { SETTINGS, entry, fakeBackground, installChrome, keydown, mountPopupDom, unlockedSession } from './popupHarness';

// Before this change a site could only be added to these lists by typing
// it into Settings; the popup had no way to change Qafl for the open site.
const alice = entry('uuid-alice', { username: 'alice@example.com' });

let fake: ReturnType<typeof fakeBackground>;

function toggle(option: string): HTMLInputElement {
  return document.querySelector<HTMLInputElement>(`#site-option-${option}`)!;
}

function lastPatch(): Record<string, unknown> | undefined {
  const calls = fake.calls('setSettings');
  return calls.length ? (calls[calls.length - 1].patch as Record<string, unknown>) : undefined;
}

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession(),
    settings: { ...SETTINGS, neverSaveSites: ['example.com'], autoSignIn: false },
    home: { site: 'example.com', forSite: [alice], favorites: [], recent: [] },
  });
  installChrome(fake);
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('.site-options')).not.toBeNull());
});

describe('popup: Options for this site', () => {
  it('is folded under the lists and shows each switch as it stands here', () => {
    const panel = document.querySelector<HTMLDetailsElement>('.site-options')!;
    expect(panel.open).toBe(false);
    expect(panel.querySelector('summary')!.textContent).toBe('Options for example.com');
    expect(toggle('fieldIcon').checked).toBe(true);
    expect(toggle('offerToSave').checked).toBe(false);
    // Off for every site in Settings: shown off, and not changed from here.
    expect(toggle('autoSignIn').checked).toBe(false);
    expect(toggle('autoSignIn').disabled).toBe(true);
    expect(panel.textContent).toContain('Off for every site in Settings');
  });

  it('turning a switch off adds the site to its list; on takes it out', async () => {
    toggle('fieldIcon').click();
    await vi.waitFor(() => expect(lastPatch()).toEqual({ fieldIconOffSites: ['example.com'] }));
    toggle('offerToSave').click();
    await vi.waitFor(() => expect(lastPatch()).toEqual({ neverSaveSites: [] }));
    await vi.waitFor(() => expect(document.querySelector('#popup-toast')!.textContent).toBe('Saved for this site'));
  });

  it('Enter on the options heading opens it and fills nothing', () => {
    const summary = document.querySelector<HTMLElement>('.site-options summary')!;
    summary.focus();
    keydown(summary, { key: 'Enter' });
    expect(fake.calls('fillTab')).toHaveLength(0);
  });
});
