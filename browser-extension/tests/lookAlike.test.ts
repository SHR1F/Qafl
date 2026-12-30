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

import { describe, expect, it } from 'vitest';
import { lookAlikeSearches, looksLike } from '../src/shared/lookAlike';

/** Page, saved site: real addresses that belong to themselves. None may ever raise the warning. */
const REAL: [page: string, saved: string][] = [
  // The same company under another ending, or its other address
  ['amazon.de', 'amazon.com'], ['amazon.co.uk', 'amazon.com'], ['google.com.eg', 'google.com'], ['ebay.fr', 'ebay.com'],
  ['microsoftonline.com', 'microsoft.com'], ['login.microsoftonline.com', 'microsoft.com'], ['live.com', 'microsoft.com'],
  ['icloud.com', 'apple.com'], ['youtube.com', 'google.com'], ['gmail.com', 'google.com'], ['googlemail.com', 'google.com'],
  ['steampowered.com', 'steamcommunity.com'], ['githubusercontent.com', 'github.com'], ['github.io', 'github.com'],
  ['facebookmail.com', 'facebook.com'], ['messenger.com', 'facebook.com'], ['amazonaws.com', 'amazon.com'],
  ['paypal-community.com', 'paypal.com'], ['paypalobjects.com', 'paypal.com'], ['netflixtechblog.com', 'netflix.com'],
  ['discordapp.com', 'discord.com'], ['discord.gg', 'discord.com'], ['t.me', 'telegram.org'], ['x.com', 'twitter.com'],
  ['office365.com', 'office.com'], ['office.com', 'microsoft.com'], ['adobelogin.com', 'adobe.io'], ['microsoftsupport.com', 'microsoft.com'],
  // Different companies whose names are one letter apart
  ['notion.so', 'motion.com'], ['usemotion.com', 'notion.so'], ['twitch.tv', 'switch.com'], ['gitlab.com', 'github.com'],
  ['stripe.com', 'strive.com'], ['salesforge.com', 'salesforce.com'], ['medium.com', 'tedium.com'], ['asana.com', 'arana.com'],
  ['chess.com', 'chase.com'], ['slack.com', 'black.com'], ['zoom.us', 'loom.com'], ['canva.com', 'canvas.com'],
  ['airtable.com', 'airtime.com'], ['booking.com', 'cooking.com'], ['target.com', 'targets.com'], ['bitly.com', 'bitty.com'],
  ['openai.com', 'open.ai'], ['otter.ai', 'other.ai'], ['wise.com', 'wish.com'], ['linear.app', 'linea.app'],
  ['coinbase.com', 'coinbene.com'], ['bitwarden.com', 'bitdefender.com'], ['trello.com', 'cello.com'], ['figma.com', 'sigma.com'],
  // Names that hold another name
  ['snapple.com', 'apple.com'], ['pineapple.com', 'apple.com'], ['purchase.com', 'chase.com'], ['facebooks-fans.com', 'facebook.com'],
  ['steamdb.info', 'steampowered.com'], ['redditstatic.com', 'reddit.com'], ['unlinkedin.com', 'linkedin.com'],
  ['paper-chase.com', 'chase.com'], ['github-readme-stats.vercel.app', 'github.com'], ['amazon-watch.org', 'amazon.com'],
  // Common words with common words
  ['bank-login.com', 'bank.com'], ['mail-support.com', 'mail.com'], ['cloud-security.com', 'cloud.com'], ['login.gov', 'login.com'],
  ['shop-support.com', 'shop.com'], ['account-help.com', 'account.com'],
  // Libraries, schools, offices and translators that carry the real address inside their own
  ['www.jstor.org.proxy.lib.umich.edu', 'jstor.org'], ['www.nature.com.ezproxy.uni-giessen.de', 'nature.com'],
  ['www.nature.com.libproxy.ucl.ac.uk', 'nature.com'], ['outlook.office.com.mcas.ms', 'office.com'],
  ['www-paypal-com.translate.goog', 'paypal.com'],
  // Not names at all
  ['192.168.1.1', '192.168.1.10'], ['localhost', 'local.host'], ['10.0.0.1', 'paypal.com'],
  ['login.qafl.test', 'shop.qafl.test'],
];

/** Page, saved site: addresses made to be mistaken for the saved one. */
const DRESSED_UP: [page: string, saved: string][] = [
  // Letters that look the same
  ['paypa1.com', 'paypal.com'], ['g00gle.com', 'google.com'], ['rnicrosoft.com', 'microsoft.com'], ['arnazon.com', 'amazon.com'],
  ['faceb00k.com', 'facebook.com'], 
  ['xn--80ak6aa92e.com', 'apple.com'], ['xn--pypal-4ve.com', 'paypal.com'], ['lnstagram.com', 'instagram.com'],
  // A slip of the finger
  ['gooogle.com', 'google.com'], ['facebok.com', 'facebook.com'], ['payapl.com', 'paypal.com'], ['gihtub.com', 'github.com'],
  ['pay-pal.com', 'paypal.com'], ['netfllix.com', 'netflix.com'],
  // The name with something official beside it
  ['paypal-login.com', 'paypal.com'], ['secure-paypal.net', 'paypal.com'], ['paypal-account-verify.com', 'www.paypal.com'],
  ['paypalverify.com', 'paypal.com'], ['loginpaypal.com', 'paypal.com'], ['paypa1-login.com', 'paypal.com'],
  ['support-chase.com', 'chase.com'], ['www.lumen-support.help', 'https://lumen.example/login'],
  // The real address inside another
  ['www.paypal.com.secure-login.xyz', 'paypal.com'], ['paypal.com-login.info', 'paypal.com'], ['accounts.google.com.verify.ru', 'google.com'],
];

describe('an address that dresses up as a saved one', () => {
  it.each(REAL)('stays quiet: %s with %s saved', (page, saved) => {
    expect(looksLike(page, saved)).toBe(false);
    expect(looksLike('https://' + page + '/login', 'https://' + saved + '/')).toBe(false);
  });

  it.each(DRESSED_UP)('speaks up: %s with %s saved', (page, saved) => {
    expect(looksLike(page, saved)).toBe(true);
    expect(looksLike('https://' + page.replace(/\.$/, '') + '/signin?next=/', saved)).toBe(true);
  });

  it('a site is never compared with itself', () => {
    for (const [, saved] of DRESSED_UP) expect(looksLike(saved, saved)).toBe(false);
  });

  it('asks the vault for a few letters that bring the saved site, never for the whole address', () => {
    for (const [page, saved] of DRESSED_UP) {
      const searches = lookAlikeSearches(page);
      expect(searches.length).toBeGreaterThan(0);
      expect(searches.length).toBeLessThanOrEqual(6);
      expect(searches.every(query => query.length === 3)).toBe(true);
      const host = saved.replace(/^https:\/\//, '');
      expect(searches.some(query => host.includes(query)), `${page} finds ${saved} with ${searches.join(' ')}`).toBe(true);
    }
  });

  it('gives up quietly on what is not an address', () => {
    for (const text of ['', 'my bank', 'about:blank', 'xn--', 'xn--a.com', 'https://']) {
      expect(looksLike(text, 'paypal.com')).toBe(false);
      expect(() => lookAlikeSearches(text)).not.toThrow();
    }
  });
});
