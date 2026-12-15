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

export const en = {
  searchQafl: 'Search Qafl…',
  searchLabel: 'Search all your logins',
  noResults: 'Nothing found',
  otherSite: 'Other site',
  otherSiteFill: 'This login is saved for {saved}. Fill it on {site}?',
  fillHere: 'Fill here',
  strongPassword: 'Use a strong password',
  generateAnother: 'Generate another password',
  fillCode: 'Fill code',
  unlockToFill: 'Unlock Qafl to fill',
  noLogins: 'No logins for this site',
  noCode: 'No one-time code for this site',
  connectDesktop: 'Connect Qafl for desktop',
  unavailable: 'Qafl is not available right now',
  error: 'Qafl did not answer. Check that Qafl for desktop is open, then try again.',
  menuLabel: 'Qafl logins',
  codeRefreshes: 'Code refreshes in {seconds} seconds',
  crossNotice: 'This sign-in form comes from {frame}, inside {top}.',
  crossFill: 'Fill on {frame}',
  cancel: 'Cancel',
  otherAccounts: 'Other accounts',
  noLoginFor: 'No saved password for {account}',
  signingInAs: 'Signing in as {account}',
  saveAfterSignIn: 'Sign in, and Qafl will offer to save it.',
  lastUsedHere: 'Last used here',
  fillHint: 'Fill ↵',
  forSite: 'For {site}',
  openQaflAction: 'Open Qafl',
  openQaflFailed: 'Click the Qafl button in the toolbar to open it.',
  generatePassword: 'Generate password',
  searchAll: 'Search all logins',
};

export const ar: Record<keyof typeof en, string> = {
  searchQafl: 'بحث في قفل…',
  searchLabel: 'ابحث في كل بيانات دخولك',
  noResults: 'لم يُعثر على شيء',
  otherSite: 'موقع آخر',
  otherSiteFill: 'بيانات الدخول هذه محفوظة لـ {saved}. هل تملؤها في {site}؟',
  fillHere: 'تعبئة هنا',
  strongPassword: 'استخدم كلمة مرور قوية',
  generateAnother: 'إنشاء كلمة مرور أخرى',
  fillCode: 'تعبئة الرمز',
  unlockToFill: 'افتح قفل للتعبئة',
  noLogins: 'لا توجد بيانات دخول لهذا الموقع',
  noCode: 'لا يوجد رمز لمرة واحدة لهذا الموقع',
  connectDesktop: 'اتصل بتطبيق قفل',
  unavailable: 'قفل غير متاح الآن',
  error: 'لم يستجب قفل. تأكّد أن قفل لسطح المكتب مفتوح ثم حاول مجددًا.',
  menuLabel: 'بيانات دخول قفل',
  codeRefreshes: 'يتجدد الرمز خلال {seconds} ث',
  crossNotice: 'نموذج الدخول هذا من {frame} داخل {top}.',
  crossFill: 'تعبئة في {frame}',
  cancel: 'إلغاء',
  otherAccounts: 'حسابات أخرى',
  noLoginFor: 'لا توجد كلمة مرور محفوظة لـ {account}',
  signingInAs: 'تسجيل الدخول باسم {account}',
  saveAfterSignIn: 'سجّل الدخول وسيعرض عليك قفل حفظها.',
  lastUsedHere: 'آخر ما استُخدم هنا',
  fillHint: 'تعبئة ↵',
  forSite: 'لموقع {site}',
  openQaflAction: 'فتح قفل',
  openQaflFailed: 'انقر زر قفل في شريط الأدوات لفتحه.',
  generatePassword: 'إنشاء كلمة مرور',
  searchAll: 'البحث في كل بيانات الدخول',
};

export type MenuLanguage = 'en' | 'ar';

export function t(language: MenuLanguage, key: keyof typeof en, values: Record<string, string | number> = {}): string {
  const table: Record<keyof typeof en, string> = language === 'ar' ? ar : en;
  return table[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}
