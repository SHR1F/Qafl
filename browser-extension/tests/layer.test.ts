// @vitest-environment jsdom

import { describe, expect, it } from 'vitest';
import { overlayParent } from '../src/content/ui/layer';

describe('overlay parent', () => {
  it('is <html> for an ordinary field', () => {
    document.body.innerHTML = '<form><input id="u"></form>';
    expect(overlayParent(document.getElementById('u')!)).toBe(document.documentElement);
  });

  it('is the dialog for a field in a modal dialog, also through a shadow root', () => {
    document.body.innerHTML = '<dialog id="d"><div id="host"></div></dialog>';
    const dialog = document.getElementById('d') as HTMLDialogElement;
    const root = document.getElementById('host')!.attachShadow({ mode: 'open' });
    root.innerHTML = '<input id="inner">';
    const inner = root.getElementById('inner')!;
    // jsdom has no top layer; stand in for the :modal match.
    const matches = Element.prototype.matches;
    Element.prototype.matches = function (this: Element, selector: string) {
      if (selector === ':modal') return this === dialog;
      return matches.call(this, selector);
    };
    try {
      expect(overlayParent(inner)).toBe(dialog);
    } finally {
      Element.prototype.matches = matches;
    }
  });

  it('is <html> for a non-modal dialog', () => {
    document.body.innerHTML = '<dialog open><input id="u"></dialog>';
    expect(overlayParent(document.getElementById('u')!)).toBe(document.documentElement);
  });
});
