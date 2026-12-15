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

import type { UiLanguage } from '../shared/language';

export const en = {
  brand: 'Qafl Browser',
  settingsTitle: 'Settings',
  general: 'General',
  language: 'Language',
  languageAuto: 'Automatic (browser language)',
  languageHint: "Automatic uses your browser's language. A website's language never changes it.",
  autofill: 'Autofill',
  fieldIcon: 'Show the Qafl icon in fields',
  openMenuOnFocus: 'Open the menu on focus',
  autoSignIn: 'Sign in automatically',
  autoSignInHint: 'After you pick a login, Qafl fills it and presses Next and Sign in for you. It stops at a CAPTCHA, a passkey prompt or a wrong password, and never submits sign-up, password-change or payment forms.',
  autoSignInOffAdd: "Don't sign in automatically on",
  autoSignInOffSites: 'Fill only, never sign in, on these sites',
  noAutoSignInOffSites: 'No sites',
  invalidSite: 'Enter a domain name like example.com.',
  add: 'Add',
  iconExceptions: 'Field icon exceptions',
  noExceptions: 'No exceptions',
  saving: 'Saving',
  offerToSave: 'Offer to save logins',
  neverSaveSites: 'Never save for these sites',
  noNeverSaveSites: 'None',
  removeSite: 'Remove {site}',
  remove: 'Remove',
  clipboard: 'Clipboard',
  clipboardFollowsDesktop: 'Clears with the timeout set in Qafl for desktop',
  shortcuts: 'Shortcuts',
  shortcutNotSet: 'Not set',
  manageShortcuts: 'Open browser shortcut settings',
  manageShortcutsFirefox: 'To change shortcuts in Firefox, open about:addons, click the gear icon, and choose Manage Extension Shortcuts.',
  shortcutOpenPopup: 'Open the Qafl popup',
  shortcutFillLogin: 'Fill the best matching login',
  shortcutGeneratePassword: 'Open the password generator',
  about: 'About',
  extensionVersion: 'Extension version',
  desktopVersion: 'Qafl for desktop version',
  protocol: 'Protocol',
  compatibility: 'Compatibility',
  connection: 'Connection',
  compatOk: 'Compatible',
  compatDesktopTooOld: 'Qafl for desktop is too old',
  compatExtensionTooOld: 'This extension is too old',
  compatUnknown: 'Unknown',
  statusUnlocked: 'Unlocked',
  statusLocked: 'Locked',
  statusDisconnected: 'Not connected',
  statusUnassociated: 'Not associated',
  unknown: 'Unknown',
  error: 'Could not complete the request. Try again.',
};

export const ar: Record<keyof typeof en, string> = {
  brand: 'قفل للمتصفح',
  settingsTitle: 'الإعدادات',
  general: 'عام',
  language: 'اللغة',
  languageAuto: 'تلقائي (لغة المتصفح)',
  languageHint: 'الوضع التلقائي يستخدم لغة متصفحك، ولا تغيّرها لغة أي موقع.',
  autofill: 'التعبئة التلقائية',
  fieldIcon: 'إظهار أيقونة قفل في الحقول',
  openMenuOnFocus: 'فتح القائمة عند التركيز',
  autoSignIn: 'تسجيل الدخول تلقائيًا',
  autoSignInHint: 'بعد اختيار بيانات الدخول، يملؤها قفل ويضغط «التالي» و«تسجيل الدخول» نيابةً عنك. يتوقف عند اختبار CAPTCHA أو طلب مفتاح مرور أو كلمة مرور خاطئة، ولا يرسل أبدًا نماذج إنشاء الحساب أو تغيير كلمة المرور أو الدفع.',
  autoSignInOffAdd: 'عدم تسجيل الدخول تلقائيًا على',
  autoSignInOffSites: 'التعبئة فقط دون تسجيل الدخول على هذه المواقع',
  noAutoSignInOffSites: 'لا توجد مواقع',
  invalidSite: 'أدخل اسم نطاق مثل example.com.',
  add: 'إضافة',
  iconExceptions: 'استثناءات أيقونة الحقل',
  noExceptions: 'لا توجد استثناءات',
  saving: 'الحفظ',
  offerToSave: 'اقتراح حفظ بيانات الدخول',
  neverSaveSites: 'عدم الحفظ أبداً لهذه المواقع',
  noNeverSaveSites: 'لا شيء',
  removeSite: 'إزالة {site}',
  remove: 'إزالة',
  clipboard: 'الحافظة',
  clipboardFollowsDesktop: 'تُمسح بعد المهلة المضبوطة في قفل لسطح المكتب',
  shortcuts: 'الاختصارات',
  shortcutNotSet: 'غير معيّن',
  manageShortcuts: 'فتح إعدادات اختصارات المتصفح',
  manageShortcutsFirefox: 'لتغيير الاختصارات في فايرفوكس، افتح about:addons ثم انقر أيقونة الترس واختر إدارة اختصارات الإضافات.',
  shortcutOpenPopup: 'فتح نافذة قفل المنبثقة',
  shortcutFillLogin: 'تعبئة بيانات الدخول الأكثر مطابقة',
  shortcutGeneratePassword: 'فتح مولّد كلمات المرور',
  about: 'حول',
  extensionVersion: 'إصدار الامتداد',
  desktopVersion: 'إصدار قفل لسطح المكتب',
  protocol: 'البروتوكول',
  compatibility: 'التوافق',
  connection: 'الاتصال',
  compatOk: 'متوافق',
  compatDesktopTooOld: 'قفل لسطح المكتب قديم جداً',
  compatExtensionTooOld: 'هذا الامتداد قديم جداً',
  compatUnknown: 'غير معروف',
  statusUnlocked: 'مفتوحة',
  statusLocked: 'مقفلة',
  statusDisconnected: 'غير متصل',
  statusUnassociated: 'غير مرتبط',
  unknown: 'غير معروف',
  error: 'تعذّر إكمال الطلب. حاول مجدداً.',
};

export type OptionsKey = keyof typeof en;
export type Translator = (key: OptionsKey, values?: Record<string, string | number>) => string;

/** Interpolates {placeholder} values over the options string table. */
export function translate(
  language: UiLanguage,
  key: OptionsKey,
  values: Record<string, string | number> = {},
): string {
  return (language === 'ar' ? ar : en)[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}

export function makeTranslator(language: UiLanguage): Translator {
  return (key, values) => translate(language, key, values);
}
