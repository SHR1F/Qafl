import { describe, expect, it } from 'vitest';
import {
  below, defaultGenerator, defaultGeneratorOptions, generate, generatePassword, PASSPHRASE_WORDS,
} from '../src/shared/generator';
import type { RandomFill } from '../src/shared/generator';

/** Deterministic mulberry32 word source for tests. */
function seededRandom(seed: number): RandomFill {
  let state = seed >>> 0;
  const next = () => {
    state = (state + 0x6d2b79f5) >>> 0;
    let t = state;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return (t ^ (t >>> 14)) >>> 0;
  };
  return array => {
    for (let i = 0; i < array.length; i++) array[i] = next();
    return array;
  };
}

describe('generator (contract options)', () => {
  it('uses the platform CSPRNG by default and honours the length', () => {
    const { password } = generate(defaultGeneratorOptions);
    expect(password).toHaveLength(20);
  });

  it('is deterministic under a seeded source', () => {
    const a = generate(defaultGeneratorOptions, seededRandom(42));
    const b = generate(defaultGeneratorOptions, seededRandom(42));
    expect(a).toEqual(b);
  });

  it('rejects words at the limit instead of taking them modulo size (no bias)', () => {
    let calls = 0;
    const random: RandomFill = array => {
      array[0] = calls++ === 0 ? 0xffffffff : 9;
      return array;
    };
    const { password } = generate(
      { ...defaultGeneratorOptions, letters: false, symbols: false, avoidLookAlikes: false, length: 8 },
      random,
    );
    expect(password).toBe('99999999');
    expect(calls).toBe(9);
  });

  it('passes a chi-square uniformity check on 100k seeded draws', () => {
    const random = seededRandom(20261210);
    const options = {
      ...defaultGeneratorOptions, letters: false, symbols: false, avoidLookAlikes: false, length: 8,
    };
    const draws = 100_000;
    const counts = new Array<number>(10).fill(0);
    for (let i = 0; i < draws; i++) {
      for (const ch of generate(options, random).password) counts[ch.charCodeAt(0) - 48]++;
    }
    const expected = (draws * 8) / 10;
    const chiSquare = counts.reduce((sum, observed) => sum + ((observed - expected) ** 2) / expected, 0);
    // df = 9; 27.877 is the p=0.001 critical value. The seeded source makes
    // this deterministic, so a biased sampler lands far above it.
    expect(chiSquare).toBeLessThan(27.877);
  });

  it('honours character-class options and look-alike removal', () => {
    const digitsOnly = generate(
      { ...defaultGeneratorOptions, letters: false, symbols: false, length: 64 }, seededRandom(7),
    );
    expect(digitsOnly.password).toMatch(/^[0-9]{64}$/);
    const noSymbols = generate(
      { ...defaultGeneratorOptions, symbols: false, length: 64 }, seededRandom(7),
    );
    expect(noSymbols.password).toMatch(/^[A-Za-z0-9]{64}$/);
    expect(noSymbols.password).not.toMatch(/[Il1O0o]/);
    const withLookAlikes = generate(
      { ...defaultGeneratorOptions, avoidLookAlikes: false, length: 64 }, seededRandom(7),
    );
    expect(withLookAlikes.password).toMatch(/^[A-Za-z0-9!@#$%^&*()\-_=+\[\]{};:,.?]{64}$/);
  });

  it('throws when no character class is selected', () => {
    expect(() => generate(
      { ...defaultGeneratorOptions, letters: false, digits: false, symbols: false },
    )).toThrow();
  });

  it('clamps length to 8..64', () => {
    expect(generate({ ...defaultGeneratorOptions, length: 1 }, seededRandom(1)).password).toHaveLength(8);
    expect(generate({ ...defaultGeneratorOptions, length: 99 }, seededRandom(1)).password).toHaveLength(64);
  });

  it('reports strengthBits as log2(alphabet^length)', () => {
    // Digits with look-alikes removed: "23456789" (8 symbols), length 8 -> exactly 24 bits.
    const digits = generate(
      { ...defaultGeneratorOptions, letters: false, symbols: false, length: 8 }, seededRandom(3),
    );
    expect(digits.strengthBits).toBe(24);
    // Default alphabet: 48 letters + 8 digits + 23 symbols = 79, length 20.
    const standard = generate(defaultGeneratorOptions, seededRandom(3));
    expect(standard.strengthBits).toBeCloseTo(20 * Math.log2(79), 10);
  });

  it('generates passphrases from the bundled EFF list', () => {
    expect(PASSPHRASE_WORDS).toHaveLength(7776);
    // The EFF list is lowercase a-z apart from four hyphenated words
    // (drop-down, felt-tip, t-shirt, yo-yo).
    expect(PASSPHRASE_WORDS.every(word => /^[a-z-]+$/.test(word))).toBe(true);
    const { password, strengthBits } = generate({
      ...defaultGeneratorOptions, mode: 'passphrase', words: 5, separator: '.', capitalize: true,
    }, seededRandom(11));
    const words = password.split('.');
    expect(words).toHaveLength(5);
    expect(words.every(word => /^[A-Z][a-z-]+$/.test(word))).toBe(true);
    for (const word of words) expect(PASSPHRASE_WORDS).toContain(word.toLowerCase());
    expect(strengthBits).toBeCloseTo(5 * Math.log2(7776), 10);
  });

  it('clamps passphrase word count to 3..10', () => {
    const few = generate(
      { ...defaultGeneratorOptions, mode: 'passphrase', words: 1, separator: '.' }, seededRandom(5),
    );
    expect(few.password.split('.')).toHaveLength(3);
    const many = generate(
      { ...defaultGeneratorOptions, mode: 'passphrase', words: 99, separator: '.' }, seededRandom(5),
    );
    expect(many.password.split('.')).toHaveLength(10);
  });

  it('below() stays in range', () => {
    const random = seededRandom(99);
    for (let i = 0; i < 1000; i++) {
      const value = below(7, random);
      expect(value).toBeGreaterThanOrEqual(0);
      expect(value).toBeLessThan(7);
    }
  });
});

describe('legacy generator used by the current popup/inline surfaces', () => {
  it('guarantees every enabled class and scores entropy', () => {
    for (let i = 0; i < 20; i++) {
      const { password } = generatePassword({ ...defaultGenerator, length: 8 });
      expect(password).toMatch(/[A-Z]/);
      expect(password).toMatch(/[a-z]/);
      expect(password).toMatch(/[0-9]/);
      expect(password).toMatch(/[^A-Za-z0-9]/);
    }
    expect(generatePassword(defaultGenerator).entropy).toBeGreaterThan(100);
  });
});
