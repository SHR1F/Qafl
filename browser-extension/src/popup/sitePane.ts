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

import { displayHost, el, lineRow, paneTitle, showCopied, copyBadge, switchRow, type PopupEnv } from './kit';
import type { PopupKey } from './strings';

/** The three things Qafl does on a site, each with its own switch. */
export type SiteOption = 'fieldIcon' | 'offerToSave' | 'autoSignIn';
export const SITE_OPTIONS = ['fieldIcon', 'offerToSave', 'autoSignIn'] as const satisfies readonly SiteOption[];

export interface SiteOptions {
  /** Each switch as it stands for this site (on = Qafl does it here). */
  values: Record<SiteOption, boolean>;
  /** Switches whose global setting is off: shown off and not changeable here. */
  globallyOff: SiteOption[];
}

export interface SitePaneHandlers {
  onSiteOption(option: SiteOption, on: boolean): void;
  /** Copies a description of the page's form; resolves once it is in the clipboard. */
  onReportSite(): Promise<void>;
}

const LABELS: Record<SiteOption, PopupKey> = {
  fieldIcon: 'siteShowIcon',
  offerToSave: 'siteOfferSave',
  autoSignIn: 'siteAutoSignIn',
};

export function renderSitePane(
  container: HTMLElement, site: string, options: SiteOptions, env: PopupEnv, handlers: SitePaneHandlers,
): void {
  container.className = 'pane site-pane';
  const switches = el('div', 'group');
  for (const option of SITE_OPTIONS) {
    const off = options.globallyOff.includes(option);
    const detail = off ? env.t('siteOffEverywhere') : option === 'autoSignIn' ? env.t('siteAutoSignInHint') : '';
    switches.append(switchRow(`site-option-${option}`, env.t(LABELS[option]), !off && options.values[option],
      on => handlers.onSiteOption(option, on), detail, off));
  }
  const copy = el('button', 'quiet', copyBadge(), env.t('copy'));
  copy.type = 'button';
  copy.id = 'report-site';
  copy.addEventListener('click', () => {
    void handlers.onReportSite().then(() => showCopied(copy)).catch(() => {});
  });
  const report = el('div', 'group', lineRow(
    { icon: 'info', title: [env.t('reportSite')], detail: env.t('reportSiteHint'), end: [copy] }));
  container.replaceChildren(
    paneTitle([env.t('onSite', { site: site || displayHost(env.tabUrl) })], env.t('back'), () => env.goHome()),
    el('div', 'pane-scroll', switches, report));
}
