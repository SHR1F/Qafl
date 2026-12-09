// @vitest-environment jsdom

declare global {
  interface ImportMeta {
    glob<T>(pattern: string, options?: { query?: string; import?: string; eager?: boolean }): Record<string, T>;
  }
}

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { classifyField } from '../../src/content/detect/classify';
import { collectInputs } from '../../src/content/detect/collect';
import { fieldsIn, fillOtpGroup, formKind, scopeFor } from '../../src/content/formDetector';

interface Expected {
  username?: string | null;
  password?: string | null;
  newPasswords?: string[];
  otp?: string | null;
  otpGroup?: string[] | null;
  anchor?: string;
  scope?: string;
  kinds?: Record<string, string | null>;
}

const fixtureModules = import.meta.glob<string>('../fixtures/forms/*.html', {
  query: '?raw', import: 'default', eager: true,
});
const fixtureNames = Object.keys(fixtureModules).sort();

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
  const raw = fixtureModules[name];
  const match = raw.match(/<script type="application\/json" id="expected">([\s\S]*?)<\/script>/);
  if (!match) throw new Error(`${name} has no expected block`);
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

describe('fixture corpus', () => {
  it('ships at least 40 fixtures', () => {
    expect(fixtureNames.length).toBeGreaterThanOrEqual(40);
  });

  for (const name of fixtureNames) {
    it(name, () => {
      const expected = loadFixture(name);
      const anchorId = expected.scope === 'document' ? undefined
        : expected.anchor ?? expected.password ?? expected.newPasswords?.[0] ?? expected.username
          ?? expected.otp ?? expected.otpGroup?.[0]
          ?? collectInputs(document)[0]?.id;
      const anchor = anchorId ? byId(anchorId) : undefined;
      const fields = anchor ? fieldsIn(scopeFor(anchor), anchor) : fieldsIn(document);
      const label = `${name}: `;
      expect(fields.username?.id ?? null, `${label}username`).toBe(expected.username ?? null);
      expect(fields.password?.id ?? null, `${label}password`).toBe(expected.password ?? null);
      expect(fields.newPasswords.map(input => input.id), `${label}newPasswords`)
        .toEqual(expected.newPasswords ?? []);
      expect(fields.otp?.id ?? null, `${label}otp`).toBe(expected.otp ?? null);
      expect(fields.otpGroup?.map(input => input.id) ?? null, `${label}otpGroup`)
        .toEqual(expected.otpGroup ?? null);
      for (const [id, kind] of Object.entries(expected.kinds ?? {})) {
        expect(formKind(byId(id)), `${label}formKind #${id}`).toBe(kind ?? undefined);
      }
      if (expected.otpGroup?.length) {
        const group = expected.otpGroup.map(byId);
        const code = group.map((_, position) => String((position + 1) % 10)).join('');
        expect(fillOtpGroup(group, code), `${label}fillOtpGroup`).toBe(true);
        expect(group.map(input => input.value), `${label}filled boxes`).toEqual([...code]);
      }
    });
  }

  it('classifies every field of the largest fixture in under 2 ms (median of 20)', () => {
    let largest = fixtureNames[0];
    let largestCount = -1;
    for (const name of fixtureNames) {
      const count = (fixtureModules[name].match(/<input/g) ?? []).length;
      if (count > largestCount) { largest = name; largestCount = count; }
    }
    loadFixture(largest);
    const inputs = collectInputs(document);
    expect(inputs.length).toBe(largestCount);
    for (let warmup = 0; warmup < 3; warmup++) inputs.map(classifyField);
    const durations: number[] = [];
    for (let run = 0; run < 20; run++) {
      const start = performance.now();
      inputs.map(classifyField);
      durations.push(performance.now() - start);
    }
    durations.sort((a, b) => a - b);
    const median = (durations[9] + durations[10]) / 2;
    expect(median, `${largest} median classification time`).toBeLessThan(2);
  });
});
