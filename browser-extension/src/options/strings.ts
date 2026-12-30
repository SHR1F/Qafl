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
  brand: 'Qafl',
  settingsTitle: 'Qafl in this browser',
  connecting: 'Looking for the Qafl app',
  openVault: 'Connected to {vault}, which is open',
  open: 'Connected, and the vault is open',
  locked: 'Connected. The vault is locked',
  notConnected: 'This browser is not connected to your vault yet',
  notRunning: 'The Qafl app is not running',
  error: 'That was not saved. Try again.',
  sentence: 'Qafl {fields}, {signIn}, and {save}.',
  inFields: 'In sign-in fields',
  fieldsClick: 'shows my logins when I click a field',
  fieldsButton: 'waits for me to press its button in a field',
  fieldsQuiet: 'shows my logins when I click a field, with no button in it',
  fieldsOff: 'stays out of fields',
  afterFilling: 'After filling',
  signInYes: 'signs in for me',
  signInNo: 'leaves signing in to me',
  newLogins: 'New logins and changed passwords',
  saveYes: 'offers to save new logins',
  saveNo: 'never offers to save',
  signInLimits: 'It never presses the button for you when you create an account, change a password or pay.',
  signInOffNote: 'You can still fill from the popup and with the keyboard.',
  clipboardClear: 'Clear what I copy after',
  clipboardClearHint: 'Only if the clipboard still holds it.',
  seconds: '{seconds} s',
  never: 'Never',
  language: 'Language',
  languageHint: 'A website never changes it.',
  languageAuto: 'Like the browser',
  sitesTitle: 'Sites with their own rules',
  site: 'Site',
  ruleIcon: 'ق in fields',
  ruleSignIn: 'Sign in for me',
  ruleSave: 'Offer to save',
  ruleFor: '{rule} on {site}',
  offEverywhere: 'Off for every site',
  noSites: 'No exceptions',
  noSitesHint: 'Turn something off for a site from the popup, or add a site here.',
  addSite: 'Add a site',
  addSiteHelp: 'Then turn off what you do not want there.',
  invalidSite: 'Write it like example.com',
  add: 'Add a site',
  removeSite: 'Treat {site} like every other site',
  shortcuts: 'Shortcuts',
  shortcutNotSet: 'Not set',
  manageShortcuts: 'Change them in the browser',
  manageShortcutsFirefox: 'Open about:addons, press the gear, then Manage Extension Shortcuts.',
  shortcutOpenPopup: 'Open Qafl',
  shortcutFillLogin: 'Fill the best match',
  shortcutGeneratePassword: 'Make a password',
  about: 'About',
  versions: 'Add-on {addon}, app {app}',
  versionAlone: 'Add-on {addon}',
  compatOk: 'They work together',
  compatDesktopTooOld: 'The Qafl app is too old for this add-on. Update the app.',
  compatExtensionTooOld: 'This add-on is too old for the Qafl app. Update the add-on.',
  compatUnknown: 'Open the Qafl app to check that they work together.',
};

export const ar: Record<keyof typeof en, string> = {
  brand: 'قفل',
  settingsTitle: 'قفل في هذا المتصفح',
  connecting: 'نبحث عن تطبيق قفل',
  openVault: 'متصل بـ {vault}، وهي مفتوحة',
  open: 'متصل، والخزنة مفتوحة',
  locked: 'متصل. الخزنة مقفلة',
  notConnected: 'هذا المتصفح غير متصل بخزنتك بعد',
  notRunning: 'تطبيق قفل لا يعمل الآن',
  error: 'لم يُحفظ ذلك. حاول ثانية.',
  sentence: 'قفل {fields}، و{signIn}، و{save}.',
  inFields: 'في حقول الدخول',
  fieldsClick: 'يعرض حساباتي عندما أنقر حقلًا',
  fieldsButton: 'ينتظر حتى أضغط زره في الحقل',
  fieldsQuiet: 'يعرض حساباتي عندما أنقر حقلًا، بلا زر فيه',
  fieldsOff: 'لا يظهر في الحقول',
  afterFilling: 'بعد الملء',
  signInYes: 'يسجّل الدخول عني',
  signInNo: 'يترك لي تسجيل الدخول',
  newLogins: 'بيانات الدخول الجديدة وكلمات المرور المتغيّرة',
  saveYes: 'يعرض حفظ بيانات الدخول الجديدة',
  saveNo: 'لا يعرض الحفظ أبدًا',
  signInLimits: 'لا يضغط الزر عنك أبدًا عند إنشاء حساب أو تغيير كلمة مرور أو الدفع.',
  signInOffNote: 'يمكنك الملء من النافذة ومن لوحة المفاتيح كالمعتاد.',
  clipboardClear: 'امسح ما أنسخه بعد',
  clipboardClearHint: 'فقط إن كانت الحافظة ما زالت تحمله.',
  seconds: '{seconds} ث',
  never: 'أبدًا',
  language: 'اللغة',
  languageHint: 'لا يغيّرها أي موقع.',
  languageAuto: 'مثل المتصفح',
  sitesTitle: 'مواقع لها قواعد خاصة',
  site: 'الموقع',
  ruleIcon: 'ق في الحقول',
  ruleSignIn: 'الدخول عني',
  ruleSave: 'عرض الحفظ',
  ruleFor: '{rule} في {site}',
  offEverywhere: 'مُطفأ لكل المواقع',
  noSites: 'لا استثناءات',
  noSitesHint: 'أوقف أي شيء لموقع من النافذة، أو أضف موقعًا هنا.',
  addSite: 'إضافة موقع',
  addSiteHelp: 'ثم أوقف ما لا تريده هناك.',
  invalidSite: 'اكتبه مثل example.com',
  add: 'إضافة موقع',
  removeSite: 'معاملة {site} مثل كل المواقع',
  shortcuts: 'الاختصارات',
  shortcutNotSet: 'غير محدد',
  manageShortcuts: 'غيّرها من المتصفح',
  manageShortcutsFirefox: 'افتح about:addons ثم اضغط الترس ثم إدارة اختصارات الإضافات.',
  shortcutOpenPopup: 'فتح قفل',
  shortcutFillLogin: 'ملء أفضل تطابق',
  shortcutGeneratePassword: 'إنشاء كلمة مرور',
  about: 'حول',
  versions: 'الإضافة {addon}، التطبيق {app}',
  versionAlone: 'الإضافة {addon}',
  compatOk: 'يعملان معًا',
  compatDesktopTooOld: 'تطبيق قفل أقدم من هذه الإضافة. حدّث التطبيق.',
  compatExtensionTooOld: 'هذه الإضافة أقدم من تطبيق قفل. حدّث الإضافة.',
  compatUnknown: 'افتح تطبيق قفل لنتأكّد أنهما يعملان معًا.',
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
