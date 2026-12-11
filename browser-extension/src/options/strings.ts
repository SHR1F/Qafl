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
  brand: 'Qafl Browser',
  settingsTitle: 'Settings',
  autofill: 'Autofill',
  fieldIcon: 'Show the Qafl icon in fields',
  openMenuOnFocus: 'Open the menu on focus',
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
  autofill: 'التعبئة التلقائية',
  fieldIcon: 'إظهار أيقونة قفل في الحقول',
  openMenuOnFocus: 'فتح القائمة عند التركيز',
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

/** Same placeholder syntax as shared/i18n.ts, over this area's own table. */
export function translate(
  language: Language,
  key: OptionsKey,
  values: Record<string, string | number> = {},
): string {
  return (language === 'ar' ? ar : en)[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}

export function makeTranslator(language: Language): Translator {
  return (key, values) => translate(language, key, values);
}
