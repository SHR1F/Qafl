// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { fieldsIn, safeFormDestination, scopeFor } from '../src/content/detect/form';
import { fillFields, liveInput, verifyFill } from '../src/content/fill';
import type { FillTarget } from '../src/content/fill';

/**
 * Fills against the real framework builds the e2e corpus uses (vendored in
 * e2e/fixtures/vendor), so a change to the fill path that a framework no
 * longer sees fails here in seconds, not only in the browser run.
 */

const vendorModules = import.meta.glob<string>('../e2e/fixtures/vendor/*.js', {
  query: '?raw', import: 'default', eager: true,
});
const vendor = (name: string): string => {
  const source = vendorModules['../e2e/fixtures/vendor/' + name];
  if (!source) throw new Error('Missing vendored build ' + name);
  return source;
};
const loaded = new Set<string>();
function load(name: string, exported?: string): void {
  if (loaded.has(name)) return;
  loaded.add(name);
  // UMD/IIFE builds attach themselves to the global object; a `var X = ...`
  // global build is exported by name.
  new Function(vendor(name) + (exported ? `;globalThis.${exported} = ${exported};` : '')).call(globalThis);
}

type AnyGlobal = typeof globalThis & Record<string, any>;
const g = globalThis as AnyGlobal;

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(0, 0, 240, 32));
  document.body.innerHTML = '';
});
afterEach(() => {
  document.body.innerHTML = '';
});

async function fillLogin(username: string, password: string): Promise<{ filled: boolean; stuck: boolean }> {
  const pass = document.querySelector<HTMLInputElement>('input[type="password"]')!;
  const fields = fieldsIn(scopeFor(pass), pass);
  const written: FillTarget[] = [];
  const filled = fillFields(fields, { username, password }, undefined, written);
  const stuck = filled ? await verifyFill(written) : false;
  return { filled, stuck };
}

describe('fill reaches framework state', () => {
  it('React 18 controlled inputs', async () => {
    load('react-18.3.1.min.js');
    load('react-dom-18.3.1.min.js');
    const { React, ReactDOM } = g;
    const state: Record<string, string> = {};
    function App() {
      const [user, setUser] = React.useState('');
      const [pass, setPass] = React.useState('');
      state.user = user;
      state.pass = pass;
      return React.createElement('form', null,
        React.createElement('input', { type: 'email', autoComplete: 'username', value: user,
          onChange: (event: Event) => setUser((event.target as HTMLInputElement).value) }),
        React.createElement('input', { type: 'password', autoComplete: 'current-password', value: pass,
          onChange: (event: Event) => setPass((event.target as HTMLInputElement).value) }));
    }
    const host = document.body.appendChild(document.createElement('div'));
    const root = ReactDOM.createRoot(host);
    ReactDOM.flushSync(() => root.render(React.createElement(App)));
    expect(await fillLogin('alice@example.com', 'secret-1')).toEqual({ filled: true, stuck: true });
    expect(state).toEqual({ user: 'alice@example.com', pass: 'secret-1' });
    root.unmount();
  });

  it('React that drops the first change: verify notices and writes again', async () => {
    load('react-18.3.1.min.js');
    load('react-dom-18.3.1.min.js');
    const { React, ReactDOM } = g;
    const state: Record<string, string> = {};
    function useField(key: string) {
      const [value, setValue] = React.useState('');
      const seen = React.useRef(false);
      state[key] = value;
      return { value, onChange: (event: Event) => {
        if (!seen.current) { seen.current = true; return; }
        setValue((event.target as HTMLInputElement).value);
      } };
    }
    function App() {
      const user = useField('user');
      const pass = useField('pass');
      return React.createElement('form', null,
        React.createElement('input', { autoComplete: 'username', ...user }),
        React.createElement('input', { type: 'password', autoComplete: 'current-password', ...pass }));
    }
    const host = document.body.appendChild(document.createElement('div'));
    const root = ReactDOM.createRoot(host);
    ReactDOM.flushSync(() => root.render(React.createElement(App)));
    const result = await fillLogin('alice', 'secret-2');
    expect(result).toEqual({ filled: true, stuck: true });
    expect(state).toEqual({ user: 'alice', pass: 'secret-2' });
    root.unmount();
  });

  it('Vue 3 v-model (including .trim and .lazy)', async () => {
    load('vue-3.5.13.global.prod.js', 'Vue');
    document.body.innerHTML = `<div id="app"><form>
      <input autocomplete="username" v-model.trim="user">
      <input type="password" autocomplete="current-password" v-model.lazy="pass"></form></div>`;
    const app = g.Vue.createApp({ data: () => ({ user: '', pass: '' }) });
    const vm = app.mount('#app');
    expect(await fillLogin('alice', 'secret-3')).toEqual({ filled: true, stuck: true });
    expect({ user: vm.user, pass: vm.pass }).toEqual({ user: 'alice', pass: 'secret-3' });
    app.unmount();
  });

  it('Angular 20 template-driven ngModel and a reactive control', async () => {
    load('angular-20.3.min.js');
    document.body.innerHTML = '<app-login></app-login>';
    const ref = await g.QaflAngular.mount('app-login', {
      fields: ['user', 'pass'],
      template: `<form><input name="user" autocomplete="username" [(ngModel)]="model.user">
        <input type="password" autocomplete="current-password" [formControl]="form.controls.pass"></form>`,
    });
    expect(await fillLogin('alice', 'secret-4')).toEqual({ filled: true, stuck: true });
    const component = ref.components[0].instance;
    expect(component.model.user).toBe('alice');
    expect(component.form.controls.pass.value).toBe('secret-4');
    ref.destroy();
  });
});

describe('forms that commit on blur', () => {
  it('Angular updateOn blur: the last field is committed without leaving it', async () => {
    load('angular-20.3.min.js');
    document.body.innerHTML = '<app-blur></app-blur>';
    const ref = await g.QaflAngular.mount('app-blur', {
      fields: ['user', 'pass'],
      updateOn: 'blur',
      template: `<form><input autocomplete="username" [formControl]="form.controls.user">
        <input type="password" autocomplete="current-password" [formControl]="form.controls.pass"></form>`,
    });
    expect(await fillLogin('alice', 'secret-7')).toEqual({ filled: true, stuck: true });
    const component = ref.components[0].instance;
    expect(component.form.getRawValue()).toEqual({ user: 'alice', pass: 'secret-7' });
    expect(document.activeElement).toBe(document.querySelector('input[type="password"]'));
    ref.destroy();
  });
});

describe('fill sequence', () => {
  it('raises the events a typing person raises, in order, and focuses each field', () => {
    document.body.innerHTML = `<form><input autocomplete="username"><input type="password"></form>`;
    const [user, pass] = Array.from(document.querySelectorAll('input'));
    const seen: string[] = [];
    for (const type of ['focus', 'keydown', 'keypress', 'beforeinput', 'input', 'keyup', 'change']) {
      user.addEventListener(type, () => seen.push(type + (type === 'input' ? ':' + user.value : '')));
    }
    const fields = fieldsIn(scopeFor(pass), pass);
    expect(fillFields(fields, { username: 'alice', password: 'pw' })).toBe(true);
    expect(seen).toEqual(['focus', 'keydown', 'keypress', 'beforeinput', 'input:alice', 'keyup', 'change']);
    expect(document.activeElement).toBe(pass);
  });

  it('synthetic key events name no key, so page shortcuts and Enter handlers never fire', () => {
    document.body.innerHTML = `<form><input type="password"></form>`;
    const [pass] = Array.from(document.querySelectorAll('input'));
    const keys: string[] = [];
    pass.addEventListener('keydown', event => keys.push(event.key));
    fillFields(fieldsIn(scopeFor(pass), pass), { password: 'pw' });
    expect(keys).toEqual(['']);
  });
});

describe('fields the page replaced', () => {
  it('liveInput follows a re-rendered field by id, then name, then autocomplete', () => {
    document.body.innerHTML = `<form><input id="u" name="user" autocomplete="username"></form>`;
    const old = document.querySelector('input')!;
    document.querySelector('form')!.innerHTML = '<input id="u" name="user" autocomplete="username">';
    const fresh = document.querySelector('input')!;
    expect(old.isConnected).toBe(false);
    expect(liveInput(old)).toBe(fresh);
    document.querySelector('form')!.innerHTML = '<input name="user">';
    expect(liveInput(old)).toBe(document.querySelector('input'));
    document.querySelector('form')!.innerHTML = '<input autocomplete="username">';
    expect(liveInput(old)).toBe(document.querySelector('input'));
    document.querySelector('form')!.innerHTML = '<input name="other"><input name="other2">';
    expect(liveInput(old)).toBeUndefined();
  });

  it('verify rewrites a field whose element was replaced after the fill', async () => {
    document.body.innerHTML = `<form><input id="u" autocomplete="username"><input id="p" type="password"></form>`;
    const pass = document.getElementById('p') as HTMLInputElement;
    const written: FillTarget[] = [];
    fillFields(fieldsIn(scopeFor(pass), pass), { username: 'alice', password: 'pw-5' }, undefined, written);
    // The page re-renders the username field empty, as a keyed re-render
    // that did not see the change would.
    const fresh = document.createElement('input');
    fresh.id = 'u';
    fresh.autocomplete = 'username';
    document.getElementById('u')!.replaceWith(fresh);
    expect(await verifyFill(written)).toBe(true);
    expect(fresh.value).toBe('alice');
  });

  it('verify reports false when a field cannot be found or written', async () => {
    document.body.innerHTML = `<form><input id="p" type="password"></form>`;
    const pass = document.getElementById('p') as HTMLInputElement;
    const written: FillTarget[] = [];
    fillFields(fieldsIn(scopeFor(pass), pass), { password: 'pw-6' }, undefined, written);
    document.querySelector('form')!.innerHTML = '';
    expect(await verifyFill(written)).toBe(false);
  });
});

describe('form destinations', () => {
  async function destination(page: string, action: string): Promise<boolean> {
    const { JSDOM } = await import('jsdom');
    const dom = new JSDOM(`<form action="${action}"><input type="password"></form>`, { url: page });
    return safeFormDestination(dom.window.document.querySelector('input') as unknown as HTMLInputElement);
  }

  it('script-handled forms are filled', async () => {
    expect(await destination('https://www.example.com/login', 'javascript:void(0)')).toBe(true);
    expect(await destination('https://www.example.com/login', 'JavaScript:;')).toBe(true);
    expect(await destination('https://www.example.com/login', '#')).toBe(true);
    expect(await destination('https://www.example.com/login', '')).toBe(true);
  });

  it('a parent or child host of the page is the same site', async () => {
    expect(await destination('https://www.example.com/login', 'https://example.com/session')).toBe(true);
    expect(await destination('https://example.com/login', 'https://auth.example.com/session')).toBe(true);
  });

  it('other sites, sibling hosts and https-to-http posts are refused', async () => {
    expect(await destination('https://www.example.com/login', 'https://evil.example/collect')).toBe(false);
    expect(await destination('https://login.example.com/', 'https://tracker.example.com/collect')).toBe(false);
    expect(await destination('https://www.example.com/login', 'http://www.example.com/session')).toBe(false);
    expect(await destination('https://example.com/login', 'https://notexample.com/session')).toBe(false);
  });
});
