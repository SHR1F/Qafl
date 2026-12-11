import { describe, expect, it } from 'vitest';
import { hostOf, publicSuffix, registrableDomain } from '../src/shared/psl';

describe('public suffix list', () => {
  it.each([
    ['www.example.com', 'example.com'],
    ['example.com', 'example.com'],
    ['deep.sub.example.com', 'example.com'],
    ['www.example.co.uk', 'example.co.uk'],
    ['example.co.uk', 'example.co.uk'],
    ['shop.example.co.uk', 'example.co.uk'],
    ['www.example.com.au', 'example.com.au'],
    ['user.github.io', 'user.github.io'],
    ['other.github.io', 'other.github.io'],
    ['a.user.github.io', 'user.github.io'],
    ['www.example.co.jp', 'example.co.jp'],
    ['example.unknowntld', 'example.unknowntld'],
  ] as const)('registrableDomain(%j) === %j', (input, expected) => {
    expect(registrableDomain(input)).toBe(expected);
  });

  it('keeps github.io subdomains on separate registrable domains', () => {
    expect(registrableDomain('https://alice.github.io/login')).not.toBe(
      registrableDomain('https://bob.github.io/login'),
    );
  });

  it('handles ports, case, paths and trailing dots', () => {
    expect(registrableDomain('https://WWW.Example.COM:8443/sign-in?x=1')).toBe('example.com');
    expect(registrableDomain('www.example.com.')).toBe('example.com');
    expect(registrableDomain('EXAMPLE.CO.UK')).toBe('example.co.uk');
  });

  it('returns localhost and IP addresses unchanged', () => {
    expect(registrableDomain('localhost:3000')).toBe('localhost');
    expect(registrableDomain('http://localhost:8080/app')).toBe('localhost');
    expect(registrableDomain('127.0.0.1:8080')).toBe('127.0.0.1');
    expect(registrableDomain('192.168.1.5')).toBe('192.168.1.5');
  });

  it('returns a bare public suffix unchanged', () => {
    expect(registrableDomain('co.uk')).toBe('co.uk');
    expect(registrableDomain('github.io')).toBe('github.io');
  });

  it('applies wildcard and exception rules (PSL ck examples)', () => {
    // *.ck makes www.ck a public suffix; the !www.ck exception prevails,
    // so the suffix of x.www.ck is ck and the registrable domain www.ck.
    expect(publicSuffix('x.www.ck')).toBe('ck');
    expect(registrableDomain('x.www.ck')).toBe('www.ck');
    // One label beyond a wildcard suffix is itself a public suffix.
    expect(publicSuffix('y.z.ck')).toBe('z.ck');
  });

  it('extracts hosts from URLs and bare hosts', () => {
    expect(hostOf('https://User@Example.com:443/a')).toBe('example.com');
    expect(hostOf('example.com:8080/path')).toBe('example.com');
    expect(hostOf('')).toBe('');
    expect(publicSuffix('www.example.co.uk')).toBe('co.uk');
    expect(publicSuffix('user.github.io')).toBe('github.io');
  });
});
