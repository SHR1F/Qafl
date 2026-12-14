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

import type { Language } from '../shared/messages';

export const en = {
  searchPlaceholder: 'Search Qafl',
  statusUnlocked: 'Unlocked',
  statusLocked: 'Locked',
  statusDisconnected: 'Not connected',
  statusUnassociated: 'Not associated',
  vault: 'Vault',
  generator: 'Generator',
  settings: 'Settings',
  forSitePrefix: 'For ',
  reportSite: 'Report a problem on this site',
  reportSiteHint: "Copies a description of this page's sign-in form, with no passwords or typed values, to paste into a report. Nothing is sent.",
  reportCopied: 'Copied. It has no passwords or typed values; paste it into your report.',
  otherAccounts: 'Other accounts on this site',
  noPasswordForPrefix: 'No saved password for ',
  favorites: 'Favorites',
  recentlyUsed: 'Recently used',
  noLoginsForSitePrefix: 'No logins for ',
  saveLogin: '＋ Save a login',
  noResults: 'No logins match your search',
  loading: 'Connecting to Qafl…',
  copyUsername: 'Copy username',
  copyPassword: 'Copy password',
  copyCode: 'Copy code',
  expired: 'Expired',
  fill: 'Fill',
  openInQafl: 'Open in Qafl',
  openAndFill: 'Open and fill',
  openFailed: "Couldn't open this login's website",
  back: 'Back',
  username: 'Username',
  password: 'Password',
  oneTimeCode: 'One-time code',
  notes: 'Notes',
  revealPassword: 'Reveal password',
  hidePassword: 'Hide password',
  copied: 'Copied',
  copiedClears: 'Copied · clears in {seconds} s',
  codeRefreshesIn: 'Code refreshes in {seconds} s',
  move: 'Move',
  details: 'Details',
  clear: 'Clear',
  search: 'Search',
  connectDesktopTitle: 'Connect Qafl for desktop',
  stepInstall: 'Install or open Qafl for desktop',
  stepEnable: 'Settings → Browser & passkeys → turn on this browser',
  stepReturn: 'Come back here',
  tryAgain: 'Try again',
  connectBrowserTo: 'Connect this browser to {database}?',
  connect: 'Connect',
  lockedTitle: 'Qafl is locked',
  unlockQafl: 'Unlock Qafl',
  desktopName: 'Qafl for desktop',
  versionDesktopTooOldTitle: 'Update Qafl for desktop',
  versionDesktopTooOldBody: 'This extension needs a newer version of Qafl for desktop.',
  versionExtensionTooOldTitle: 'Update this extension',
  versionExtensionTooOldBody: 'A newer version of this extension is available. Update it from your browser’s extension settings.',
  protocol1Search: 'Update Qafl for desktop to search your whole vault.',
  error: 'Could not complete the request. Try again.',
  fillError: 'Could not fill. Focus a matching field and try again.',
  saveFormTitle: 'Title',
  save: 'Save',
  cancel: 'Cancel',
  loginSaved: 'Login saved',
  genPassword: 'Password',
  genPassphrase: 'Passphrase',
  genLength: 'Length',
  genLetters: 'Letters',
  genDigits: 'Digits',
  genSymbols: 'Symbols',
  genAvoidLookAlikes: 'Avoid look-alikes',
  genWords: 'Words',
  genSeparator: 'Separator',
  genCapitalise: 'Capitalise',
  genStrength: '{bits} bits',
  genCopy: 'Copy',
  genFill: 'Fill',
  genRegenerate: 'Regenerate',
};

export const ar: Record<keyof typeof en, string> = {
  searchPlaceholder: 'ابحث في قفل',
  statusUnlocked: 'مفتوحة',
  statusLocked: 'مقفلة',
  statusDisconnected: 'غير متصل',
  statusUnassociated: 'غير مرتبط',
  vault: 'الخزنة',
  generator: 'المولّد',
  settings: 'الإعدادات',
  forSitePrefix: 'لدى ',
  reportSite: 'الإبلاغ عن مشكلة في هذا الموقع',
  reportSiteHint: 'ينسخ وصفًا لنموذج تسجيل الدخول في هذه الصفحة، دون كلمات مرور أو قيم مكتوبة، لتلصقه في بلاغك. لا يُرسل أي شيء.',
  reportCopied: 'تم النسخ. لا يحتوي على كلمات مرور أو قيم مكتوبة؛ الصقه في بلاغك.',
  otherAccounts: 'حسابات أخرى على هذا الموقع',
  noPasswordForPrefix: 'لا توجد كلمة مرور محفوظة لـ ',
  favorites: 'المفضلة',
  recentlyUsed: 'المستخدمة مؤخراً',
  noLoginsForSitePrefix: 'لا توجد بيانات دخول لدى ',
  saveLogin: '＋ حفظ بيانات دخول',
  noResults: 'لا توجد بيانات دخول مطابقة لبحثك',
  loading: 'جارٍ الاتصال بقفل…',
  copyUsername: 'نسخ اسم المستخدم',
  copyPassword: 'نسخ كلمة المرور',
  copyCode: 'نسخ الرمز',
  expired: 'منتهية الصلاحية',
  fill: 'تعبئة',
  openInQafl: 'فتح في قفل',
  openAndFill: 'افتح واملأ',
  openFailed: 'تعذّر فتح موقع بيانات الدخول هذه',
  back: 'رجوع',
  username: 'اسم المستخدم',
  password: 'كلمة المرور',
  oneTimeCode: 'رمز لمرة واحدة',
  notes: 'ملاحظات',
  revealPassword: 'إظهار كلمة المرور',
  hidePassword: 'إخفاء كلمة المرور',
  copied: 'تم النسخ',
  copiedClears: 'تم النسخ · يُمسح بعد {seconds} ث',
  codeRefreshesIn: 'يتجدد الرمز خلال {seconds} ث',
  move: 'تنقّل',
  details: 'التفاصيل',
  clear: 'مسح',
  search: 'بحث',
  connectDesktopTitle: 'اتصل بقفل لسطح المكتب',
  stepInstall: 'ثبّت قفل لسطح المكتب أو افتحه',
  stepEnable: 'الإعدادات ← المتصفح ومفاتيح المرور ← فعّل هذا المتصفح',
  stepReturn: 'ارجع إلى هنا',
  tryAgain: 'حاول مجدداً',
  connectBrowserTo: 'الاتصال بهذا المتصفح بـ {database}؟',
  connect: 'اتصال',
  lockedTitle: 'قفل مقفل',
  unlockQafl: 'فتح قفل',
  desktopName: 'قفل لسطح المكتب',
  versionDesktopTooOldTitle: 'حدّث قفل لسطح المكتب',
  versionDesktopTooOldBody: 'يحتاج هذا الامتداد إلى إصدار أحدث من قفل لسطح المكتب.',
  versionExtensionTooOldTitle: 'حدّث هذا الامتداد',
  versionExtensionTooOldBody: 'يتوفر إصدار أحدث من هذا الامتداد. حدّثه من إعدادات الامتدادات في متصفحك.',
  protocol1Search: 'حدّث قفل لسطح المكتب للبحث في خزنتك كلها.',
  error: 'تعذّر إكمال الطلب. حاول مجدداً.',
  fillError: 'تعذّرت التعبئة. حدّد حقلاً مناسباً وحاول مجدداً.',
  saveFormTitle: 'العنوان',
  save: 'حفظ',
  cancel: 'إلغاء',
  loginSaved: 'حُفظت بيانات الدخول',
  genPassword: 'كلمة مرور',
  genPassphrase: 'عبارة مرور',
  genLength: 'الطول',
  genLetters: 'حروف',
  genDigits: 'أرقام',
  genSymbols: 'رموز',
  genAvoidLookAlikes: 'تجنّب المحارف المتشابهة',
  genWords: 'كلمات',
  genSeparator: 'فاصل',
  genCapitalise: 'تكبير الحروف',
  genStrength: '{bits} بت',
  genCopy: 'نسخ',
  genFill: 'تعبئة',
  genRegenerate: 'إنشاء من جديد',
};

export type PopupKey = keyof typeof en;
export type Translator = (key: PopupKey, values?: Record<string, string | number>) => string;

/**
 * Interpolates {placeholder} values, the same syntax as shared/i18n.ts.
 * The shared translate() only accepts its own key union, so each area
 * translates over its own table here; src/shared/i18n.ts stays untouched.
 */
export function translate(
  language: Language,
  key: PopupKey,
  values: Record<string, string | number> = {},
): string {
  return (language === 'ar' ? ar : en)[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}

export function makeTranslator(language: Language): Translator {
  return (key, values) => translate(language, key, values);
}
