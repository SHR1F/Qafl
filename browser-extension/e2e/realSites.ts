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

/**
 * The site fixtures in e2e/sites/real: one per public sign-in page,
 * built from the structure of that page (field names, steps, buttons,
 * frames, shadow DOM, timing), never from its code or artwork, and never
 * tested against the live site or a real account. Each site has two fake
 * accounts in the e2e vault, so a wrong account offered or filled shows.
 */

export type Shape = 'two-step' | 'two-page' | 'single' | 'no-form' | 'iframe' | 'shadow' | 'popup' | 'modal'
  | 'late' | 'redraw' | 'otp' | 'captcha' | 'arabic' | 'phone' | 'bank';

export interface RealSite {
  id: string;
  name: string;
  /** Host the first page is served from. */
  host: string;
  start: string;
  shapes: Shape[];
  /** The account field on the first step (inside `frame` when set). */
  identifier: string;
  /** The password field. */
  password: string;
  /** The page's own Next button, for the "typed account" run. */
  next?: string;
  /** The iframe that holds the form. */
  frame?: string;
  /** Click this first (opens a modal or a popup window). */
  opener?: string;
  /** The opener opens a popup window that holds the sign-in. */
  popup?: boolean;
  /** Host of the page that holds the form (the vault entries' host). */
  formHost: string;
  /** The accounts as the person types them: [first saved, second saved]. */
  accounts: [string, string];
  /** The accounts as saved in the vault, when they differ from the typed form. */
  saved?: [string, string];
  totp?: boolean;
  /** Whether "Sign in automatically" is expected to finish the sign-in. */
  completes: boolean;
  /** Why not, when it is not. */
  stopsBecause?: string;
}

const mail = (id: string): [string, string] => [`alice.${id}@qafl.test`, `bob.${id}@qafl.test`];

export const REAL_SITES: RealSite[] = [
  { id: 'google', name: 'Google', host: 'google.qafl.test', start: '/real/google.html', shapes: ['two-step'],
    identifier: '#identifierId', password: 'input[name="Passwd"]', next: '#identifierNext', formHost: 'google.qafl.test',
    accounts: mail('google'), completes: true },
  { id: 'microsoft', name: 'Microsoft', host: 'microsoft.qafl.test', start: '/real/microsoft.html', shapes: ['two-step'],
    identifier: '#i0116', password: '#i0118', next: '#idSIButton9', formHost: 'microsoft.qafl.test',
    accounts: mail('microsoft'), completes: true },
  { id: 'apple', name: 'Apple', host: 'apple.qafl.test', start: '/real/apple.html', shapes: ['iframe', 'two-step', 'no-form'],
    identifier: '#account_name_text_field', password: '#password_text_field', next: '#sign-in',
    frame: '#aid-auth-widget-iFrame', formHost: 'idmsa.apple.qafl.test', accounts: mail('apple'), completes: true },
  { id: 'amazon', name: 'Amazon', host: 'amazon.qafl.test', start: '/real/amazon.html', shapes: ['two-page'],
    identifier: '#ap_email', password: '#ap_password', next: '#continue', formHost: 'amazon.qafl.test',
    accounts: mail('amazon'), completes: true },
  { id: 'github', name: 'GitHub', host: 'github.qafl.test', start: '/real/github.html', shapes: ['single'],
    identifier: '#login_field', password: '#password', formHost: 'github.qafl.test', accounts: mail('github'), completes: true },
  { id: 'facebook', name: 'Facebook', host: 'facebook.qafl.test', start: '/real/facebook.html', shapes: ['single'],
    identifier: '#email', password: '#pass', formHost: 'facebook.qafl.test', accounts: mail('facebook'), completes: true },
  { id: 'instagram', name: 'Instagram', host: 'instagram.qafl.test', start: '/real/instagram.html', shapes: ['single', 'late'],
    identifier: '#ig-user', password: '#ig-pass', formHost: 'instagram.qafl.test', accounts: mail('instagram'), completes: true },
  { id: 'x', name: 'X', host: 'x.qafl.test', start: '/real/x.html', shapes: ['modal', 'two-step', 'no-form'],
    identifier: '#x-text', password: '#x-pass', next: '#x-next', opener: '#open-login', formHost: 'x.qafl.test',
    accounts: mail('x'), completes: true },
  { id: 'linkedin', name: 'LinkedIn', host: 'linkedin.qafl.test', start: '/real/linkedin.html', shapes: ['single'],
    identifier: '#username', password: '#password', formHost: 'linkedin.qafl.test', accounts: mail('linkedin'), completes: true },
  { id: 'discord', name: 'Discord', host: 'discord.qafl.test', start: '/real/discord.html', shapes: ['single', 'redraw'],
    identifier: 'input[name="email"]', password: 'input[name="password"]', formHost: 'discord.qafl.test',
    accounts: mail('discord'), completes: true },
  { id: 'reddit', name: 'Reddit', host: 'reddit.qafl.test', start: '/real/reddit.html', shapes: ['single', 'shadow'],
    identifier: '#username-input', password: '#password-input', formHost: 'reddit.qafl.test',
    accounts: mail('reddit'), completes: true },
  { id: 'netflix', name: 'Netflix', host: 'netflix.qafl.test', start: '/real/netflix.html', shapes: ['single'],
    identifier: '#id_userLoginId', password: '#id_password', formHost: 'netflix.qafl.test', accounts: mail('netflix'), completes: true },
  { id: 'spotify', name: 'Spotify', host: 'spotify.qafl.test', start: '/real/spotify.html', shapes: ['single', 'no-form'],
    identifier: '#login-username', password: '#login-password', formHost: 'spotify.qafl.test',
    accounts: mail('spotify'), completes: true },
  { id: 'paypal', name: 'PayPal', host: 'shop.qafl.test', start: '/real/paypal.html', shapes: ['popup', 'two-step'],
    identifier: '#email', password: '#password', next: '#btnNext', opener: '#pay-with-paypal', popup: true,
    formHost: 'paypal.qafl.test', accounts: mail('paypal'), completes: true },
  { id: 'steam', name: 'Steam', host: 'steam.qafl.test', start: '/real/steam.html', shapes: ['single', 'late'],
    identifier: '#st-form input[type="text"]', password: '#st-form input[type="password"]', formHost: 'steam.qafl.test',
    accounts: mail('steam'), completes: true },
  { id: 'noon', name: 'Noon (Arabic)', host: 'noon.qafl.test', start: '/real/noon.html', shapes: ['arabic', 'two-step', 'no-form'],
    identifier: '#emailInput', password: '#passwordInput', next: '#noon-continue', formHost: 'noon.qafl.test',
    accounts: mail('noon'), completes: true },
  { id: 'jumia', name: 'Jumia (Arabic)', host: 'jumia.qafl.test', start: '/real/jumia.html', shapes: ['arabic', 'single'],
    identifier: '#input_identifierValue', password: '#input_password', formHost: 'jumia.qafl.test',
    accounts: mail('jumia'), completes: true },
  { id: 'vodafone', name: 'Ana Vodafone (Arabic)', host: 'vodafone.qafl.test', start: '/real/vodafone.html',
    shapes: ['arabic', 'single', 'phone'], identifier: '#username', password: '#password', formHost: 'vodafone.qafl.test',
    accounts: ['01001234567', '01009876543'], saved: ['+20 100 123 4567', '+20 100 987 6543'], completes: true },
  { id: 'cib', name: 'CIB (bank)', host: 'cib.qafl.test', start: '/real/cib.html', shapes: ['bank', 'two-page'],
    identifier: '#userId', password: '#cib-password', next: '#cib-next', formHost: 'cib.qafl.test',
    accounts: mail('cib'), completes: true },
  { id: 'nbe', name: 'NBE Al Ahly Net (bank, Arabic)', host: 'nbe.qafl.test', start: '/real/nbe.html',
    shapes: ['bank', 'arabic', 'single', 'captcha'], identifier: '#nbe-user', password: '#nbe-pass', formHost: 'nbe.qafl.test',
    accounts: mail('nbe'), completes: false, stopsBecause: 'An image CAPTCHA is on the page: the login is filled and the person types the CAPTCHA and signs in.' },
  { id: 'banquemisr', name: 'Banque Misr (bank)', host: 'banquemisr.qafl.test', start: '/real/banquemisr.html',
    shapes: ['bank', 'two-step', 'no-form'], identifier: '#bm-user', password: '#bm-pass', next: '#bm-go',
    formHost: 'banquemisr.qafl.test', accounts: mail('banquemisr'), completes: true },
  { id: 'qnb', name: 'QNB (bank)', host: 'qnb.qafl.test', start: '/real/qnb.html', shapes: ['bank', 'single', 'otp'],
    identifier: '#qnb-user', password: '#qnb-pass', formHost: 'qnb.qafl.test', accounts: mail('qnb'), totp: true, completes: true },
];

export function passwordFor(site: RealSite, which: 0 | 1): string {
  return `e2e-${site.id}-${which === 0 ? 'alice' : 'bob'}`;
}

/** The fake vault entries for every site (two accounts each). */
export function realSiteEntries(): Array<Record<string, string>> {
  return REAL_SITES.flatMap((site, index) => ([0, 1] as const).map(which => ({
    uuid: `real-${String(index).padStart(2, '0')}${which}-0000-4000-8000-${site.id.padEnd(12, '0').slice(0, 12)}`,
    name: site.name,
    host: site.formHost,
    login: (site.saved ?? site.accounts)[which],
    password: passwordFor(site, which),
    ...(site.totp ? { totpSecret: 'JBSWY3DPEHPK3PXP' } : {}),
  })));
}
