// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import {
  fieldKind, fieldsIn, formKind, scopeFor, usable, usableOtpBox,
} from '../src/content/detect/form';
import { fillOtpGroup } from '../src/content/fill';

function boxes(count: number, width = 44, height = 44): HTMLInputElement[] {
  document.body.innerHTML = '<form>' + Array.from({ length: count }, (_, i) =>
    `<input type="text" maxlength="1" inputmode="numeric" autocomplete="one-time-code" data-w="${width}" data-h="${height}" id="b${i}">`,
  ).join('') + '</form>';
  return Array.from(document.querySelectorAll<HTMLInputElement>('input'));
}

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
});

describe('usableOtpBox', () => {
  it('applies every usable() check except the 110px size rule', () => {
    document.body.innerHTML = [
      `<input type="text" maxlength="1" inputmode="numeric" data-w="44" data-h="44">`,
      `<input type="text" maxlength="1" inputmode="numeric" data-w="19" data-h="44">`,
      `<input type="text" maxlength="1" inputmode="numeric" data-w="44" data-h="19">`,
      `<input type="text" maxlength="1" inputmode="numeric" data-w="44" data-h="44" disabled>`,
      `<input type="text" maxlength="1" inputmode="numeric" data-w="44" data-h="44" readonly>`,
      `<input type="text" maxlength="1" inputmode="numeric" data-w="44" data-h="44" style="opacity:0">`,
    ].join('');
    const [small, tiny, short, disabled, readonlyBox, transparent] =
      Array.from(document.querySelectorAll<HTMLInputElement>('input'));
    expect(usable(small)).toBe(false);
    expect(usableOtpBox(small)).toBe(true);
    expect(usableOtpBox(tiny)).toBe(false);
    expect(usableOtpBox(short)).toBe(false);
    expect(usableOtpBox(disabled)).toBe(false);
    expect(usableOtpBox(readonlyBox)).toBe(false);
    expect(usableOtpBox(transparent)).toBe(false);
  });
});

describe('split one-time-code boxes at real-world size', () => {
  it('detects a 6-box group of 44px boxes and fills one character per box', () => {
    const group = boxes(6);
    expect(group.map(usable)).toEqual(Array(6).fill(false));
    expect(group.map(usableOtpBox)).toEqual(Array(6).fill(true));
    expect(group.map(fieldKind)).toEqual(Array(6).fill('otp'));
    expect(group.map(formKind)).toEqual(Array(6).fill('otp'));
    const fields = fieldsIn(scopeFor(group[2]), group[2]);
    expect(fields.otpGroup).toEqual(group);
    expect(fields.otp).toBe(group[2]);
    // The content-script fill path for a grouped OTP field.
    expect(fields.otpGroup ? fillOtpGroup(fields.otpGroup, '739014') : false).toBe(true);
    expect(group.map(box => box.value)).toEqual(['7', '3', '9', '0', '1', '4']);
  });

  it('does not fill a group with one hidden box at all', () => {
    const group = boxes(6);
    group[2].style.display = 'none';
    expect(usableOtpBox(group[2])).toBe(false);
    const fields = fieldsIn(scopeFor(group[0]), group[0]);
    const detected = fields.otpGroup;
    // Either no group is offered, or the offered group cannot take the
    // 6-digit code: no box is written in both cases.
    expect(detected ? fillOtpGroup(detected, '739014') : false).toBe(false);
    expect(boxesAllValues()).toEqual(['', '', '', '', '', '']);
    // Passing the original six (hidden included) to the filler is refused whole.
    expect(fillOtpGroup(group, '739014')).toBe(false);
    expect(group.map(box => box.value)).toEqual(['', '', '', '', '', '']);
  });

  it('does not treat a lone 44px one-time-code field as a group member', () => {
    const [lone] = boxes(1);
    expect(fieldKind(lone)).toBeUndefined();
    expect(formKind(lone)).toBeUndefined();
    expect(fieldsIn(scopeFor(lone), lone).otpGroup).toBeUndefined();
  });
});

function boxesAllValues(): string[] {
  return Array.from(document.querySelectorAll<HTMLInputElement>('input')).map(box => box.value);
}
