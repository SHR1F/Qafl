// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { detectIntent, fieldKind, fieldsIn, scopeFor, usable } from '../../src/content/detect/form';

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
});

const $ = (id: string) => document.getElementById(id) as HTMLInputElement;

describe('sign-in blocks without a <form>', () => {
  it('the block with the Sign in button is the scope, not the whole page', () => {
    document.body.innerHTML = `<input id="q" placeholder="Search">
      <div id="block"><input id="u"><input id="p" type="password"><button>Sign in</button></div>`;
    expect(scopeFor($('p'))).toBe(document.getElementById('block'));
    const fields = fieldsIn(scopeFor($('p')), $('p'));
    expect([fields.username?.id, fields.password?.id]).toEqual(['u', 'p']);
  });

  it('a show-password button does not make the field its own block', () => {
    document.body.innerHTML = `<div id="block"><input id="u" autocomplete="username">
      <div id="pw"><input id="p" type="password"><button aria-label="Show password"></button></div>
      <button>Log in</button></div>`;
    expect(scopeFor($('p'))).toBe(document.getElementById('block'));
  });

  it('a large region with many inputs is not treated as one block', () => {
    document.body.innerHTML = `<div id="page">${'<input>'.repeat(7)}<input id="p" type="password"><button>Continue</button></div>`;
    expect(scopeFor($('p'))).toBe(document);
  });

  it('a lone email field with a Next control is the first step of a sign-in', () => {
    document.body.innerHTML = `<div><span class="label">Email</span><input id="e" type="email">
      <div role="button">Next</div></div>`;
    const scope = scopeFor($('e'));
    const fields = fieldsIn(scope, $('e'));
    expect(fields.username).toBe($('e'));
    expect(detectIntent(fields, scope)).toBe('identifierFirst');
  });
});

describe('labels the page did not tie to the field', () => {
  it('reads a label element before the field and a floating label after it', () => {
    document.body.innerHTML = `<form><label>Password</label><input id="a" type="text">
      <div><input id="b" type="text"><label>Username</label></div></form>`;
    expect(fieldKind($('a'))).toBe('password');
    expect(fieldKind($('b'))).toBe('username');
  });

  it('ignores a label that names another field', () => {
    document.body.innerHTML = `<form><label for="other">Password</label><input id="a" type="text"><input id="other"></form>`;
    expect(fieldKind($('a'))).not.toBe('password');
  });
});

describe('phone-number logins and newsletters', () => {
  it('a phone field right before the password is the account field', () => {
    document.body.innerHTML = `<form><label for="m">Mobile number</label><input id="m" type="tel">
      <label for="p">Password</label><input id="p" type="password"><button>Log in</button></form>`;
    expect(fieldsIn(scopeFor($('p')), $('p')).username).toBe($('m'));
  });

  it('an email box whose button says Subscribe is left alone, with or without a form', () => {
    document.body.innerHTML = `<div><input id="n" type="email" placeholder="Your email"><button>Subscribe</button></div>`;
    expect(fieldKind($('n'))).toBeUndefined();
  });

  it('a sign-up with a newsletter checkbox still has its email field', () => {
    document.body.innerHTML = `<form><input id="e" type="email" autocomplete="email">
      <input id="p" type="password" autocomplete="new-password">
      <label><input type="checkbox"> Subscribe to our newsletter</label><button>Create account</button></form>`;
    expect(fieldKind($('e'))).toBe('username');
  });
});

describe('field size', () => {
  it('an unstyled Chromium input (153 x 21 px) is usable; a collapsed one is not', () => {
    document.body.innerHTML = '<input id="a" data-w="153" data-h="21"><input id="b" data-w="153" data-h="2">';
    expect([usable($('a')), usable($('b'))]).toEqual([true, false]);
  });
});
