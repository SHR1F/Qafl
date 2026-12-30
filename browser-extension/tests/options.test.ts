// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import {
  fakeBackground,
  installChrome,
  SETTINGS,
  unlockedSession,
} from './popupHarness';

let fake: ReturnType<typeof fakeBackground>;
let createTab: ReturnType<typeof vi.fn>;

const lists = { fieldIconOffSites: ['a.example'], neverSaveSites: ['b.example', 'c.example'] };

async function open(settings: Partial<typeof SETTINGS> = {}, session = unlockedSession()): Promise<void> {
  vi.resetModules();
  document.body.innerHTML = '<main id="settings"></main>';
  fake = fakeBackground({ session: () => session, settings: { ...structuredClone(SETTINGS), ...settings } });
  createTab = installChrome(fake).createTab;
  await import('../src/options/options');
  await vi.waitFor(() => expect(document.querySelector<HTMLSelectElement>('#in-fields')?.disabled).toBe(false));
}

const saved = (patch: object) => vi.waitFor(() =>
  expect(fake.calls('setSettings')).toContainEqual({ type: 'setSettings', patch }));
const sentence = () => {
  const copy = document.querySelector('.sentence')!.cloneNode(true) as HTMLElement;
  for (const select of copy.querySelectorAll('select')) select.remove();
  return copy.textContent;
};
const choose = (id: string, value: string) => {
  const select = document.querySelector<HTMLSelectElement>('#' + id)!;
  select.focus();
  select.value = value;
  select.dispatchEvent(new Event('change', { bubbles: true }));
};
const rule = (site: string, column: number) => document.getElementById(`rule-${column}-${site}`) as HTMLInputElement;
const flip = (input: HTMLInputElement) => { input.focus(); input.click(); };
const siteNames = () => [...document.querySelectorAll('.rules tbody th')].map(cell => cell.textContent);
const addSite = (value: string) => {
  const input = document.querySelector<HTMLInputElement>('#add-site')!;
  input.value = value;
  input.form!.requestSubmit();
};

describe('settings: what Qafl does here, as a sentence', () => {
  beforeEach(() => open());

  it('says it in one sentence whose choices are the settings', () => {
    expect(document.querySelector('h1')?.textContent).toBe('Qafl in this browser');
    expect(sentence()).toBe('Qafl waits for me to press its button in a field, signs in for me, and offers to save new logins.');
    expect(document.querySelector('.opening .fine')?.textContent).toContain('never presses the button for you when you create an account');
    for (const select of document.querySelectorAll<HTMLSelectElement>('.sentence select')) {
      expect(select.getAttribute('aria-label')).toBeTruthy();
    }
  });

  it('the first choice writes the same two settings as before, in all four ways', async () => {
    for (const [value, fieldIcon, openMenuOnFocus] of
      [['click', true, true], ['quiet', false, true], ['off', false, false], ['button', true, false]] as const) {
      choose('in-fields', value);
      await saved({ fieldIcon, openMenuOnFocus });
      await vi.waitFor(() => expect(document.querySelector<HTMLSelectElement>('#in-fields')!.value).toBe(value));
    }
  });

  it('signing in and saving are choices too, and the keyboard stays on the one that changed', async () => {
    choose('sign-in', 'no');
    await saved({ autoSignIn: false });
    await vi.waitFor(() => expect(sentence()).toContain('leaves signing in to me'));
    expect(document.activeElement?.id).toBe('sign-in');
    choose('saving', 'no');
    await saved({ offerToSave: false });
    await vi.waitFor(() => expect(sentence()).toContain('never offers to save'));
  });

  it('the logo and the line under the title say how the vault is', async () => {
    const line = () => document.querySelector('.page-state')!.textContent;
    const mark = () => document.querySelector<SVGSVGElement>('.page-title .live-mark')!.dataset.state;
    expect(line()).toBe('Connected to Main, which is open');
    expect(mark()).toBe('open');
    fake.dispatch({ connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' });
    expect(line()).toBe('Connected. The vault is locked');
    expect(mark()).toBe('locked');
  });

  it('a change that was not saved goes back, and the logo says so', async () => {
    const answer = fake.sendMessage.getMockImplementation()!;
    fake.sendMessage.mockImplementation(async (message: { type: string }) =>
      (message.type === 'setSettings' ? { ok: false, error: 'no' } : answer(message)));
    choose('saving', 'no');
    await vi.waitFor(() => expect(document.querySelector('.page-state')!.textContent).toBe('That was not saved. Try again.'));
    expect(document.querySelector<HTMLSelectElement>('#saving')!.value).toBe('yes');
  });
});

describe('settings: every site that differs, in one table', () => {
  beforeEach(() => open(lists));

  it('shows the three saved lists as rows of switches', () => {
    expect(siteNames()).toEqual(['a.example', 'b.example', 'c.example']);
    expect([...document.querySelectorAll('.rules thead th')].map(head => head.textContent))
      .toEqual(['Site', 'ق in fields', 'Sign in for me', 'Offer to save']);
    expect([0, 1, 2].map(column => rule('a.example', column).checked)).toEqual([false, true, true]);
    expect([0, 1, 2].map(column => rule('b.example', column).checked)).toEqual([true, true, false]);
    expect(rule('a.example', 0).getAttribute('aria-label')).toBe('ق in fields on a.example');
  });

  it('a switch writes only its own list, and the row stays while the page is open', async () => {
    flip(rule('b.example', 2));
    await saved({ neverSaveSites: ['c.example'] });
    flip(rule('b.example', 1));
    await saved({ autoSignInOffSites: ['b.example'] });
    expect(siteNames()).toContain('b.example');
    expect(rule('b.example', 2).checked).toBe(true);
    expect(document.activeElement).toBe(rule('b.example', 1));
  });

  it('two quick presses are both kept', async () => {
    flip(rule('b.example', 2));
    flip(rule('c.example', 2));
    await saved({ neverSaveSites: ['c.example'] });
    await saved({ neverSaveSites: [] });
  });

  it('taking a site out clears it from every list and leaves the keyboard on the next one', async () => {
    flip(rule('a.example', 1));
    await saved({ autoSignInOffSites: ['a.example'] });
    const remove = [...document.querySelectorAll<HTMLButtonElement>('.remove-site')]
      .find(button => button.getAttribute('aria-label') === 'Treat a.example like every other site')!;
    remove.click();
    await saved({ fieldIconOffSites: [], autoSignInOffSites: [] });
    await vi.waitFor(() => expect(siteNames()).toEqual(['b.example', 'c.example']));
    await vi.waitFor(() => expect(document.activeElement).toBe(rule('b.example', 0)));
  });

  it('a site added here starts like every other, with the keyboard on its first switch', async () => {
    addSite('https://www.New.example/login');
    expect(siteNames()).toContain('new.example');
    expect(document.activeElement).toBe(rule('new.example', 0));
    expect(rule('new.example', 0).checked).toBe(true);
    expect(fake.calls('setSettings')).toHaveLength(0);
    rule('new.example', 0).click();
    await saved({ fieldIconOffSites: ['a.example', 'new.example'] });
  });

  it('something that is not a site is explained under the field, until it is typed again', () => {
    addSite('my bank');
    const input = document.querySelector<HTMLInputElement>('#add-site')!;
    const help = document.getElementById(input.getAttribute('aria-describedby')!)!;
    expect(input.getAttribute('aria-invalid')).toBe('true');
    expect(help.textContent).toBe('Write it like example.com');
    input.dispatchEvent(new Event('input', { bubbles: true }));
    expect(input.hasAttribute('aria-invalid')).toBe(false);
    expect(help.textContent).toBe('Then turn off what you do not want there.');
  });

  it('a rule that is off everywhere cannot be turned on for one site, and says why', async () => {
    choose('saving', 'no');
    await vi.waitFor(() => expect(rule('a.example', 2).disabled).toBe(true));
    expect(rule('a.example', 2).checked).toBe(false);
    expect(document.querySelectorAll('.rules thead th')[3]!.textContent).toContain('Off for every site');
  });

  it('with no exceptions it says where they come from', async () => {
    await open();
    expect(document.querySelector('.rules')).toBeNull();
    expect(document.querySelector('.empty-sites')?.textContent).toContain('Turn something off for a site from the popup');
  });
});

describe('settings: the rest of the page', () => {
  beforeEach(() => open());

  it('Clear what I copy after: 10 s, 30 s (chosen at first), 60 s or Never', async () => {
    const segments = () => [...document.querySelectorAll<HTMLButtonElement>('#clipboard-clear .segment')];
    const chosen = () => segments().find(button => button.getAttribute('aria-checked') === 'true')!;
    expect(segments().map(button => button.textContent)).toEqual(['10 s', '30 s', '60 s', 'Never']);
    expect(chosen().textContent).toBe('30 s');
    segments()[3]!.click();
    await saved({ clipboardClearSeconds: 0 });
    await vi.waitFor(() => expect(chosen().textContent).toBe('Never'));
    chosen().focus();
    chosen().dispatchEvent(new KeyboardEvent('keydown', { key: 'ArrowLeft', bubbles: true }));
    await saved({ clipboardClearSeconds: 60 });
    await vi.waitFor(() => expect(document.activeElement).toBe(chosen()));
  });

  it('Language applies at once: Arabic turns the page right to left, then back', async () => {
    const option = (value: string) => document.querySelector<HTMLButtonElement>(`#language .segment[data-value="${value}"]`)!;
    expect(document.querySelector('#language')!.getAttribute('role')).toBe('radiogroup');
    option('ar').click();
    expect(document.documentElement.dir).toBe('rtl');
    expect(document.documentElement.lang).toBe('ar');
    await vi.waitFor(() => expect(document.querySelector('h1')!.textContent).toBe('قفل في هذا المتصفح'));
    expect(sentence()).toBe('قفل ينتظر حتى أضغط زره في الحقل، ويسجّل الدخول عني، ويعرض حفظ بيانات الدخول الجديدة.');
    option('en').click();
    expect(document.documentElement.dir).toBe('ltr');
    await vi.waitFor(() => expect(document.querySelector('h1')!.textContent).toBe('Qafl in this browser'));
  });

  it('shows the shortcuts and leads to the browser page that changes them', () => {
    const text = document.body.textContent!;
    expect(text).toContain('Ctrl+Shift+L');
    expect(text).toContain('Fill the best match');
    expect(text).toContain('Not set');
    document.querySelector<HTMLButtonElement>('#manage-shortcuts')!.click();
    expect(createTab).toHaveBeenCalledWith({ url: 'chrome://extensions/shortcuts' });
  });

  it('a half-typed site and the keyboard stay when the vault locks meanwhile', async () => {
    const input = document.querySelector<HTMLInputElement>('#add-site')!;
    input.focus();
    input.value = 'exam';
    input.dispatchEvent(new Event('input', { bubbles: true }));
    fake.dispatch({ connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' });
    expect(document.querySelector('.page-state')?.textContent).toBe('Connected. The vault is locked');
    expect(document.querySelector<HTMLInputElement>('#add-site')?.value).toBe('exam');
    expect(document.activeElement?.id).toBe('add-site');
    // Drawing the whole page again keeps it too.
    choose('sign-in', 'no');
    await saved({ autoSignIn: false });
    await vi.waitFor(() => expect(document.querySelector<HTMLSelectElement>('#sign-in')?.value).toBe('no'));
    expect(document.querySelector<HTMLInputElement>('#add-site')?.value).toBe('exam');
  });

  it('About: both versions and whether they work together', () => {
    const about = () => document.querySelector('#about')!;
    expect(about().textContent).toBe('Add-on 1.2.0, app 2.8.0They work together');
    fake.dispatch({ ...unlockedSession(), compatibility: 'desktopTooOld' });
    expect(about().textContent).toContain('The Qafl app is too old for this add-on. Update the app.');
    expect(about().classList.contains('line-warning')).toBe(true);
    fake.dispatch({ connection: { kind: 'disconnected', reason: 'noHost' }, protocol: 2, compatibility: 'unknown' });
    expect(about().textContent).toBe('Add-on 1.2.0Open the Qafl app to check that they work together.');
  });
});
