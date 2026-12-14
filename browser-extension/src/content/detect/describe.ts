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

import { hasCaptcha } from '../autoSubmit';
import { collectInputs, collectMatching } from './collect';
import { classifyScope, controlLabel, scopeFor } from './form';

/**
 * "Report a problem on this site": a plain-text description of the page's
 * sign-in structure, for the person to paste into a report. It names the
 * fields (type, name, id, autocomplete, labels), the buttons and frames,
 * and what Qafl detected. It never includes what is typed in a field, the
 * page's query string, or anything from the vault, and it is only copied
 * to the clipboard by the person: nothing is sent anywhere.
 */

const MAX_FIELDS = 40;
const MAX_BUTTONS = 30;

function clip(value: string | null | undefined, max = 60): string {
  const text = (value ?? '').replace(/\s+/g, ' ').trim();
  return text.length > max ? text.slice(0, max - 1) + '…' : text;
}

function visible(element: Element): boolean {
  const view = element.ownerDocument.defaultView;
  if (!view || !(element instanceof view.HTMLElement)) return false;
  if (element.hidden || element.closest('[hidden]')) return false;
  const style = view.getComputedStyle(element);
  if (style.display === 'none' || style.visibility === 'hidden') return false;
  const rect = element.getBoundingClientRect();
  return rect.width > 0 && rect.height > 0;
}

function attrs(element: Element, names: string[]): string {
  return names.flatMap(name => {
    const value = element.getAttribute(name);
    return value === null ? [] : [`${name}="${clip(value, 40)}"`];
  }).join(' ');
}

function labelOf(input: HTMLInputElement): string {
  const byFor = input.id
    ? Array.from(input.ownerDocument.getElementsByTagName('label')).find(label => label.htmlFor === input.id)
    : undefined;
  return clip((byFor ?? input.closest('label'))?.textContent ?? '');
}

function where(element: Element): string {
  const root = element.getRootNode();
  return root instanceof ShadowRoot ? ' (in shadow root)' : '';
}

function formLine(form: HTMLFormElement, here: Location): string {
  const action = form.getAttribute('action') ?? '';
  let target = 'this page';
  if (action && !action.startsWith('#') && !/^javascript:/i.test(action)) {
    try {
      const url = new URL(action, form.ownerDocument.baseURI);
      target = url.origin === here.origin ? 'same origin' : 'other origin ' + url.origin;
    } catch {
      target = 'invalid';
    }
  }
  return `form ${attrs(form, ['id', 'name', 'method'])} posts to: ${target}`;
}

/** The report for one document (one frame). */
export function describePage(doc: Document): string {
  const location = doc.location;
  const lines: string[] = [];
  const frame = doc.defaultView && doc.defaultView !== doc.defaultView.top ? 'subframe' : 'top frame';
  lines.push(`Page: ${location.origin}${location.pathname} (${frame})`);
  lines.push(`Language: ${doc.documentElement.lang || '-'}; direction: ${doc.documentElement.dir || '-'}`);

  const inputs = collectInputs(doc).filter(input => input.type !== 'hidden');
  const hidden = collectInputs(doc).length - inputs.length;
  const scopes = new Set<ParentNode>();
  for (const input of inputs) scopes.add(scopeFor(input));
  for (const scope of scopes) {
    const classified = classifyScope(scope);
    if (classified.intent === 'ignore') continue;
    const name = scope instanceof HTMLFormElement ? 'form' : scope instanceof Element ? scope.tagName.toLowerCase() : 'page';
    lines.push(`Detected: ${classified.intent} in a ${name}; fields: ${classified.kinds.join(', ') || 'none'}`);
  }
  if (!scopes.size) lines.push('Detected: no input fields');

  const forms = collectMatching(doc, 'form') as HTMLFormElement[];
  lines.push(`Forms: ${forms.length}`);
  for (const form of forms.slice(0, 10)) lines.push('  ' + formLine(form, location));

  lines.push(`Fields: ${inputs.length} shown or hideable, ${hidden} hidden`);
  for (const input of inputs.slice(0, MAX_FIELDS)) {
    const state = [visible(input) ? 'visible' : 'not visible', input.readOnly ? 'read-only' : '',
      input.disabled ? 'disabled' : '', input.form ? '' : 'no form'].filter(Boolean).join(', ');
    const label = labelOf(input);
    lines.push(`  input ${attrs(input, ['type', 'name', 'id', 'autocomplete', 'inputmode', 'aria-label', 'placeholder'])}`
      + `${label ? ` label="${label}"` : ''} [${state}]${where(input)}`);
  }

  const buttons = collectMatching(doc, 'button, input[type="submit"], input[type="button"], input[type="image"], [role="button"]');
  lines.push(`Buttons: ${buttons.length}`);
  for (const button of buttons.slice(0, MAX_BUTTONS)) {
    const type = button instanceof HTMLButtonElement || button instanceof HTMLInputElement ? button.type : 'role=button';
    lines.push(`  ${button.tagName.toLowerCase()} ${type} "${clip(controlLabel(button))}" [${visible(button) ? 'visible' : 'not visible'}]${where(button)}`);
  }

  const frames = collectMatching(doc, 'iframe');
  lines.push(`Frames: ${frames.length}`);
  for (const iframe of frames.slice(0, 10)) {
    let origin = '-';
    try {
      origin = new URL((iframe as HTMLIFrameElement).src, doc.baseURI).origin;
    } catch {
      // Unparsable or empty src.
    }
    lines.push(`  iframe from ${origin} ${attrs(iframe, ['title', 'id'])}`);
  }
  const shadowHosts = collectMatching(doc, '*').filter(element => element.shadowRoot).length;
  lines.push(`Open shadow roots: ${shadowHosts}`);
  lines.push(`CAPTCHA on the page: ${hasCaptcha(doc) ? 'yes' : 'no'}`);
  return lines.join('\n');
}
