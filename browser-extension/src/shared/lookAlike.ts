// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import { registrableDomain } from './psl';

/**
 * Does this page's address pass itself off as a site that is saved in the vault? The comparison
 * happens on this computer, with addresses only.
 *
 * Strict on purpose: a false alarm teaches people to ignore the true one. It speaks up for five
 * tricks that real companies do not use for their own second address, and stays quiet about names
 * that are merely close ("notion" and "motion"), about the same name under another ending
 * ("shop.com" and "shop.de"), and about gateways that carry another site's name for a reason.
 * tests/lookAlike.test.ts holds the list of real addresses that must never raise it.
 */

/** Characters read as another at a glance. `i` counts as `l`, as they do in most sans-serif fonts. */
const LOOKS_LIKE: Record<string, string> = {
  0: 'o', 1: 'l', 3: 'e', 4: 'a', 5: 's', 7: 't', 8: 'b', i: 'l', ı: 'l',
  // Cyrillic
  а: 'a', е: 'e', о: 'o', р: 'p', с: 'c', х: 'x', у: 'y', і: 'l', ї: 'l', ѕ: 's', ј: 'j', һ: 'h', ԁ: 'd', к: 'k', м: 'm',
  т: 't', в: 'b', н: 'h', ӏ: 'l', г: 'r', ԛ: 'q', ԝ: 'w', п: 'n',
  // Greek
  α: 'a', ο: 'o', ν: 'v', ρ: 'p', ε: 'e', ι: 'l', κ: 'k', τ: 't', υ: 'u', χ: 'x', η: 'n', ω: 'w',
};

/** What is put beside a known name to make an address sound official. */
const BAIT = new Set(('login logon signin signon sign secure security safe verify verified verification validate account accounts '
  + 'support help helpdesk service services customer update updates billing payment payments invoice refund wallet '
  + 'recovery recover restore unlock confirm confirmation alert alerts auth authenticate authentication id password').split(' '));

/**
 * The same, run into the end of the name. Shorter than BAIT: companies do run "login", "support" and
 * "account" into their own (adobelogin.com), and "online" (microsoftonline.com).
 */
const RUN_ON = new Set('secure verify verified verification validate unlock confirm confirmation recover recovery refund'.split(' '));

/** Names too common to belong to anyone. */
const COMMON = new Set(('mail email webmail shop store bank cloud online portal home admin test demo dev app apps web site blog news '
  + 'forum forums chat docs wiki server panel hosting domain office school college university hotel travel media music games').split(' '));

/** Gateways and translators that put the real address inside their own. */
const CARRIERS = ['mcas.ms', 'mcas-gov.us', 'translate.goog', 'webvpn.net'];

/** RFC 3492: "xn--80ak6aa92e" as the letters the address bar would show. */
function decodePunycode(input: string): string {
  const [base, tMin, tMax, skew, damp] = [36, 1, 26, 38, 700];
  const at = input.lastIndexOf('-');
  const output = at > 0 ? [...input.slice(0, at)] : [];
  let [n, i, bias] = [128, 0, 72];
  for (let index = at > 0 ? at + 1 : 0; index < input.length;) {
    const before = i;
    for (let weight = 1, k = base; ; k += base) {
      const code = input.charCodeAt(index++);
      const digit = code >= 97 && code <= 122 ? code - 97 : code >= 48 && code <= 57 ? code - 22 : base;
      if (digit >= base) return input;
      i += digit * weight;
      const threshold = k <= bias ? tMin : k >= bias + tMax ? tMax : k - bias;
      if (digit < threshold) break;
      weight *= base - threshold;
    }
    const length = output.length + 1;
    let delta = before === 0 ? Math.floor(i / damp) : (i - before) >> 1;
    delta += Math.floor(delta / length);
    let k = 0;
    for (; delta > ((base - tMin) * tMax) >> 1; k += base) delta = Math.floor(delta / (base - tMin));
    bias = k + Math.floor(((base - tMin + 1) * delta) / (delta + skew));
    n += Math.floor(i / length);
    i %= length;
    if (n > 0x10ffff) return input;
    output.splice(i++, 0, String.fromCodePoint(n));
  }
  return output.join('');
}

function hostOf(address: string): string {
  try {
    return new URL(address.includes('://') ? address : 'https://' + address).hostname.toLowerCase().replace(/\.$/, '');
  } catch {
    return '';
  }
}

/** The name in an address: "paypal" of www.paypal.com. Empty for a number or a bare word. */
function nameOf(domain: string): string {
  if (!domain.includes('.') || /^[\d.]+$/.test(domain)) return '';
  const label = domain.split('.')[0]!;
  return label.startsWith('xn--') ? decodePunycode(label.slice(4)) : label;
}

const plain = (name: string) => name.normalize('NFD').replace(/[\u0300-\u036f]/g, '');
const skeleton = (name: string) => [...plain(name)].map(letter => LOOKS_LIKE[letter] ?? letter).join('')
  .replaceAll('rn', 'm').replaceAll('vv', 'w');
const withoutDoubles = (name: string) => name.replace(/(.)\1+/gu, '$1');

function oneSwap(a: string, b: string): boolean {
  if (a.length !== b.length || a === b) return false;
  const at = [...a].findIndex((letter, index) => letter !== b[index]);
  return a[at] === b[at + 1] && a[at + 1] === b[at] && a.slice(at + 2) === b.slice(at + 2);
}

/** True when `page` dresses up as `saved`. Both are hosts or whole addresses. */
export function looksLike(page: string, saved: string): boolean {
  const host = hostOf(page);
  const own = registrableDomain(host);
  const theirs = registrableDomain(hostOf(saved));
  const name = nameOf(own);
  const real = nameOf(theirs);
  if (!name || !real || own === theirs || name === real) return false;
  if (CARRIERS.includes(own) || /(^|\.)(ez|lib)?proxy\d*\./.test(host) || /(^|\.)(edu|ac)(\.[a-z]{2})?$/.test(own.slice(own.indexOf('.') + 1))) return false;

  // The real address inside another: paypal.com.evil.net, paypal.com-login.net
  const inside = '.' + host;
  if (inside.includes(`.${theirs}.`) || inside.includes(`.${theirs}-`)) return true;

  if (real.length < 4 || COMMON.has(real) || BAIT.has(real)) return false;
  // Letters that only look the same: paypa1, rnicrosoft, раураl
  if (skeleton(name) === skeleton(real)) return true;
  // One slip of the finger: gooogle, facebok, payapl, pay-pal
  if (real.length >= 6 && (withoutDoubles(name) === withoutDoubles(real) || oneSwap(name, real)
    || name.replaceAll('-', '') === real)) return true;
  // The name with something official beside it: paypal-login, secure-paypal, loginpaypal, paypalverify
  const words = name.split('-');
  const known = words.findIndex(word => skeleton(word) === skeleton(real));
  if (words.length > 1 && known >= 0) return words.every((word, index) => index === known || BAIT.has(word));
  if (real.length < 5) return false;
  if (name.endsWith(real)) {
    const before = name.slice(0, -real.length);
    return before.length >= 5 && BAIT.has(before);
  }
  return name.startsWith(real) && RUN_ON.has(name.slice(real.length));
}

/** Short searches that bring the saved sites worth comparing with `page`. */
export function lookAlikeSearches(page: string): string[] {
  const host = hostOf(page);
  const own = registrableDomain(host);
  const name = plain(nameOf(own));
  if (!name) return [];
  // An l may stand for an i and the other way round, so both are tried.
  const readable = (word: string, one: string) => [...word]
    .map(letter => (letter === 'i' ? 'i' : LOOKS_LIKE[letter] ?? letter)).join('')
    .replaceAll('rn', 'm').replaceAll('vv', 'w').slice(0, 3).replaceAll(one === 'i' ? 'l' : 'i', one);
  // The words of the name, and those of an address in front of it.
  const words = [...(name.includes('-') ? [...name.split('-'), name.replaceAll('-', '')] : [name]), ...host.slice(0, -own.length).split(/[.-]/)]
    .filter(word => word.length >= 4 && !BAIT.has(word) && !COMMON.has(word));
  for (const word of [...words]) {
    const bait = [...BAIT].find(item => item.length >= 5 && word.startsWith(item) && word.length - item.length >= 4);
    if (bait) words.push(word.slice(bait.length));
  }
  // The third letter may have changed places with the fourth (gihtub).
  const queries = words.slice(0, 3).flatMap(word =>
    [readable(word, 'l'), readable(word, 'i'), ...(word.length >= 6 ? [readable(word[0]! + word[1]! + word[3]!, 'i')] : [])]);
  return [...new Set(queries)].filter(query => query.length === 3);
}
