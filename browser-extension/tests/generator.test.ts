import { describe, expect, it, vi } from 'vitest';
import { defaultGenerator, generatePassword, tokenizePassword } from '../src/shared/generator';

describe('password generation', () => {
  it('uses the platform CSPRNG and guarantees enabled classes', () => {
    const random = vi.spyOn(crypto, 'getRandomValues');
    try {
      for (let attempt = 0; attempt < 30; attempt++) {
        const { password } = generatePassword({ ...defaultGenerator, length: 8 });
        expect(password).toMatch(/[A-Z]/);
        expect(password).toMatch(/[a-z]/);
        expect(password).toMatch(/[0-9]/);
        expect(password).toMatch(/[^A-Za-z0-9]/);
      }
      expect(random).toHaveBeenCalled();
    } finally { random.mockRestore(); }
  });

  it('clamps length and uses 20 characters by default', () => {
    expect(generatePassword({ ...defaultGenerator, length: 1 }).password).toHaveLength(8);
    expect(generatePassword({ ...defaultGenerator, length: 99 }).password).toHaveLength(64);
    expect(generatePassword(defaultGenerator).password).toHaveLength(20);
  });

  it('excludes disabled classes and ambiguous characters', () => {
    const result = generatePassword({ ...defaultGenerator, upper: false, lower: false, symbols: false, length: 64 });
    expect(result.password).toMatch(/^[2-9]{64}$/);
    expect(() => generatePassword({ ...defaultGenerator, upper: false, lower: false, digits: false, symbols: false })).toThrow();
  });

  it('skips random words that would introduce modulo bias', () => {
    let calls = 0;
    const spy = vi.spyOn(crypto, 'getRandomValues').mockImplementation((array) => {
      (array as Uint32Array)[0] = calls++ === 0 ? 0xffffffff : 9;
      return array;
    });
    try {
      const result = generatePassword({ ...defaultGenerator, upper: false, lower: false, symbols: false,
        length: 8, avoidAmbiguous: false });
      expect(result.password).toBe('99999999');
      expect(calls).toBe(9);
      expect(result.entropy).toBeCloseTo(8 * Math.log2(10));
    } finally { spy.mockRestore(); }
  });

  it('scores an exact single-class space and a high-entropy password', () => {
    const weak = generatePassword({ ...defaultGenerator, upper: false, lower: false, symbols: false, length: 8 });
    expect(weak.entropy).toBe(24);
    expect(weak.strength).toBe(1);
    const high = generatePassword(defaultGenerator);
    expect(high.entropy).toBeGreaterThan(100);
    expect(high.strength).toBe(5);
  });

  it('tokenizes the password for syntax coloring without modifying any character', () => {
    expect(tokenizePassword('Qa9!')).toEqual([
      { value: 'Q', kind: 'letter' }, { value: 'a', kind: 'letter' },
      { value: '9', kind: 'digit' }, { value: '!', kind: 'symbol' },
    ]);
  });
});
