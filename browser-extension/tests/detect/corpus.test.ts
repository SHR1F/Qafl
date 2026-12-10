// @vitest-environment jsdom

declare global {
  interface ImportMeta {
    glob<T>(pattern: string, options?: { query?: string; import?: string; eager?: boolean }): Record<string, T>;
  }
}

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { collectInputs } from '../../src/content/detect/collect';
import { detectIntent, fieldsIn, formKind, scopeFor } from '../../src/content/detect/form';

interface Expected {
  intent?: string;
  username?: string | null;
  password?: string | null;
  newPasswords?: string[];
  otp?: string | null;
  otpGroup?: string[] | null;
  anchor?: string;
  scope?: string;
  kinds?: Record<string, string | null>;
}

const fixtureModules = import.meta.glob<string>('../../e2e/sites/*.html', {
  query: '?raw', import: 'default', eager: true,
});
const fixtureNames = Object.keys(fixtureModules).sort().map(name => name.split('/').pop() ?? name);
const byPath = new Map(Object.entries(fixtureModules).map(([path, raw]) => [path.split('/').pop() ?? path, raw]));

function allElements(root: ParentNode): Element[] {
  const found: Element[] = [];
  for (const child of Array.from(root.childNodes)) {
    if (!(child instanceof Element)) continue;
    found.push(child);
    if (child.shadowRoot) found.push(...allElements(child.shadowRoot));
    found.push(...allElements(child));
  }
  return found;
}

function byId(id: string): HTMLInputElement {
  const found = allElements(document).find(element => element.getAttribute('id') === id);
  if (!(found instanceof HTMLInputElement)) throw new Error(`fixture input #${id} not found`);
  return found;
}

function loadFixture(name: string): Expected {
  const raw = byPath.get(name) ?? '';
  const match = raw.match(/<script type="application\/json" id="expect">([\s\S]*?)<\/script>/);
  if (!match) throw new Error(`${name} has no expect block`);
  const expected = JSON.parse(match[1]) as Expected;
  document.body.innerHTML = raw.replace(match[0], '');
  // jsdom does not parse declarative shadow DOM; attach it like a browser would.
  for (const template of Array.from(document.querySelectorAll('template'))) {
    if (template.getAttribute('shadowrootmode') !== 'open') continue;
    const host = template.parentElement;
    if (!host || host.shadowRoot) continue;
    const root = host.attachShadow({ mode: 'open' });
    while (template.content.firstChild) root.appendChild(template.content.firstChild);
  }
  return expected;
}

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
});

describe('fixture corpus (e2e/sites)', () => {
  it('ships at least 40 fixtures and classifies at least 95% correctly', () => {
    expect(fixtureNames.length).toBeGreaterThanOrEqual(40);
    const rows: string[] = ['fixture'.padEnd(44) + 'result  detail'];
    let passed = 0;
    for (const name of fixtureNames) {
      const problems: string[] = [];
      try {
        const expected = loadFixture(name);
        const anchorId = expected.scope === 'document' ? undefined
          : expected.anchor ?? expected.password ?? expected.newPasswords?.[0] ?? expected.username
            ?? expected.otp ?? expected.otpGroup?.[0]
            ?? collectInputs(document)[0]?.id;
        const anchor = anchorId ? byId(anchorId) : undefined;
        const scope = anchor ? scopeFor(anchor) : document;
        const fields = anchor ? fieldsIn(scope, anchor) : fieldsIn(document);
        const intent = detectIntent(fields, scope);
        const check = (label: string, actual: unknown, wanted: unknown) => {
          if (JSON.stringify(actual) !== JSON.stringify(wanted)) {
            problems.push(`${label}: got ${JSON.stringify(actual)}, want ${JSON.stringify(wanted)}`);
          }
        };
        check('intent', intent, expected.intent ?? 'ignore');
        check('username', fields.username?.id ?? null, expected.username ?? null);
        check('password', fields.password?.id ?? null, expected.password ?? null);
        check('newPasswords', fields.newPasswords.map(input => input.id), expected.newPasswords ?? []);
        check('otp', fields.otp?.id ?? null, expected.otp ?? null);
        check('otpGroup', fields.otpGroup?.map(input => input.id) ?? null, expected.otpGroup ?? null);
        for (const [id, kind] of Object.entries(expected.kinds ?? {})) {
          check(`kind #${id}`, formKind(byId(id)) ?? null, kind);
        }
      } catch (error) {
        problems.push(error instanceof Error ? error.message : String(error));
      }
      if (problems.length === 0) passed++;
      rows.push(`${name.padEnd(44)}${problems.length === 0 ? 'PASS' : 'FAIL'}    ${problems.join('; ')}`);
    }
    const rate = passed / fixtureNames.length;
    rows.push(`${`${passed}/${fixtureNames.length}`.padEnd(44)}pass rate ${(rate * 100).toFixed(1)}%`);
    console.log('\n' + rows.join('\n'));
    expect(rate, `corpus pass rate ${passed}/${fixtureNames.length}`).toBeGreaterThanOrEqual(0.95);
  });
});
