// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { describePage } from '../../src/content/detect/describe';

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(0, 0, 240, 32));
});

describe('Report a problem on this site', () => {
  it('describes the sign-in structure and never what was typed', () => {
    document.body.innerHTML = `
      <form id="login" method="post" action="https://collector.example.net/x">
        <label for="u">Email</label><input id="u" name="email" type="email" autocomplete="username">
        <input id="p" name="pass" type="password" autocomplete="current-password">
        <input type="hidden" name="csrf" value="token-value-123">
        <button type="submit">Sign in</button>
      </form>
      <div class="g-recaptcha" data-sitekey="k"></div>
      <iframe src="https://idp.example.org/frame" title="Sign in"></iframe>`;
    document.querySelector<HTMLInputElement>('#u')!.value = 'person@private.example';
    document.querySelector<HTMLInputElement>('#p')!.value = 'hunter2-secret';
    const report = describePage(document);
    expect(report).toContain('Detected: login in a form');
    expect(report).toContain('posts to: other origin https://collector.example.net');
    expect(report).toContain('input type="email" name="email" id="u" autocomplete="username" label="Email"');
    expect(report).toContain('button submit "Sign in"');
    expect(report).toContain('iframe from https://idp.example.org');
    expect(report).toContain('CAPTCHA on the page: yes');
    expect(report).toContain('1 hidden');
    for (const value of ['person@private.example', 'hunter2-secret', 'token-value-123']) expect(report).not.toContain(value);
  });

  it('leaves the query string and fragment out of the page address', () => {
    window.history.replaceState({}, '', '/sign-in?session=abc123&email=x%40y.z#frag');
    document.body.innerHTML = '<input type="password">';
    const report = describePage(document);
    expect(report).toContain('/sign-in (top frame)');
    expect(report).not.toContain('abc123');
    expect(report).not.toContain('frag');
  });
});
