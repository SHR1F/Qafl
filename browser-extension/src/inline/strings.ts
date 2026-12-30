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
  searchLabel: 'Search all your logins',
  searchHint: 'Name, username or site',
  search: 'Search',
  noResults: 'Nothing found',
  otherLayout: 'Showing “{other}”: the same keys in the other language.',
  noResultsBody: 'Try part of the name, the username or the site.',
  otherSite: 'Other site',
  otherSiteTitle: 'This login belongs to {saved}',
  otherSiteBody: 'You are on {site}. Fill it here only if you are sure they are the same people.',
  fillHereAnyway: 'Fill here anyway',
  goBack: 'Go back',
  back: 'Back',
  strongPassword: 'Strong, made for this site',
  useStrongPassword: 'Use this password: {password}',
  generateAnother: 'Make another password',
  keptAsUsed: 'Saved as you use it, so it cannot get lost.',
  keptAfterChange: 'After you change it here, Qafl offers to update the saved login.',
  newPassword: 'New password',
  fillCode: 'Fill the code for {title}',
  lockedTitle: 'Your vault is locked',
  lockedBody: 'Open it on this computer to fill.',
  openVault: 'Open the vault',
  waitingTitle: 'Waiting for the Qafl app',
  waitingBody: 'Finish there and this continues by itself.',
  unlockFailed: 'The vault is still locked.',
  noLogins: 'Nothing saved for {site}',
  noLoginsBody: 'Sign in as usual and Qafl offers to save it.',
  noLoginsQuiet: 'Look for it in the vault, or type it yourself.',
  searchVault: 'Search the vault',
  notOnThisSite: 'Not on this site',
  offHere: 'The Qafl button is off on {site}. Turn it back on from Qafl in the toolbar.',
  noCode: 'No one-time code for this site',
  noCodeBody: 'Add one to this login in the Qafl app.',
  notRunningTitle: 'Qafl is not running',
  notRunningBody: 'Start it on this computer, then come back.',
  notPairedTitle: 'Qafl is not connected to this browser yet',
  notPairedBody: 'Open Qafl from the toolbar to connect. You do this once.',
  openQafl: 'Open Qafl',
  openQaflFailed: 'Click the Qafl button in the toolbar to open it.',
  tryAgain: 'Try again',
  errorTitle: 'Qafl did not answer',
  errorBody: 'It may be busy saving. Nothing was filled.',
  menuLabel: 'Qafl logins',
  codeRefreshes: 'Code refreshes in {seconds} seconds',
  crossNoticeTitle: 'This form comes from {frame}',
  crossNoticeBody: 'It sits inside {top}. Qafl fills it for the form’s own site.',
  crossFill: 'Fill on {frame}',
  cancel: 'Cancel',
  anotherAccount: 'Another account ({count})',
  noLoginFor: 'No saved password for {account}',
  signingInAs: 'Signing in as {account}',
  lastUsedHere: 'Last used here',
  fill: 'Fill',
};

export const ar: Record<keyof typeof en, string> = {
  searchLabel: 'ابحث في كل بيانات دخولك',
  searchHint: 'الاسم أو المستخدم أو الموقع',
  search: 'بحث',
  noResults: 'لم يُعثر على شيء',
  otherLayout: 'نعرض «{other}»: نفس المفاتيح باللغة الأخرى.',
  noResultsBody: 'جرّب جزءًا من الاسم أو اسم المستخدم أو الموقع.',
  otherSite: 'موقع آخر',
  otherSiteTitle: 'بيانات الدخول هذه تخص {saved}',
  otherSiteBody: 'أنت في {site}. املأها هنا فقط إن كنت متأكدًا أنهما الجهة نفسها.',
  fillHereAnyway: 'املأ هنا مع ذلك',
  goBack: 'رجوع',
  back: 'رجوع',
  strongPassword: 'قوية، أُنشئت لهذا الموقع',
  useStrongPassword: 'استخدم كلمة المرور هذه: {password}',
  generateAnother: 'إنشاء كلمة مرور أخرى',
  keptAsUsed: 'تُحفظ لحظة استخدامها فلا تضيع.',
  keptAfterChange: 'بعد تغييرها هنا يعرض قفل تحديث بيانات الدخول المحفوظة.',
  newPassword: 'كلمة جديدة',
  fillCode: 'املأ رمز {title}',
  lockedTitle: 'خزنتك مقفلة',
  lockedBody: 'افتحها على هذا الكمبيوتر للملء.',
  openVault: 'افتح الخزنة',
  waitingTitle: 'في انتظار تطبيق قفل',
  waitingBody: 'أكمل هناك ويتابع هذا وحده.',
  unlockFailed: 'ما زالت الخزنة مقفلة.',
  noLogins: 'لا شيء محفوظ لـ {site}',
  noLoginsBody: 'سجّل الدخول كالمعتاد ويعرض قفل حفظه.',
  noLoginsQuiet: 'ابحث عنه في الخزنة، أو اكتبه بنفسك.',
  searchVault: 'ابحث في الخزنة',
  notOnThisSite: 'ليس في هذا الموقع',
  offHere: 'أُوقف زر قفل في {site}. أعد تشغيله من قفل في شريط الأدوات.',
  noCode: 'لا يوجد رمز لمرة واحدة لهذا الموقع',
  noCodeBody: 'أضف رمزًا إلى بيانات الدخول هذه في تطبيق قفل.',
  notRunningTitle: 'قفل لا يعمل الآن',
  notRunningBody: 'شغّله على هذا الكمبيوتر ثم عد.',
  notPairedTitle: 'قفل غير متصل بهذا المتصفح بعد',
  notPairedBody: 'افتح قفل من شريط الأدوات للاتصال. تفعل ذلك مرة واحدة.',
  openQafl: 'فتح قفل',
  openQaflFailed: 'انقر زر قفل في شريط الأدوات لفتحه.',
  tryAgain: 'حاول ثانية',
  errorTitle: 'لم يستجب قفل',
  errorBody: 'ربما ينشغل بالحفظ. لم يُملأ شيء.',
  menuLabel: 'بيانات دخول قفل',
  codeRefreshes: 'يتجدد الرمز خلال {seconds} ث',
  crossNoticeTitle: 'هذا النموذج من {frame}',
  crossNoticeBody: 'وهو داخل {top}. يملؤه قفل لموقع النموذج نفسه.',
  crossFill: 'املأ في {frame}',
  cancel: 'إلغاء',
  anotherAccount: 'حساب آخر ({count})',
  noLoginFor: 'لا توجد كلمة مرور محفوظة لـ {account}',
  signingInAs: 'تسجيل الدخول باسم {account}',
  lastUsedHere: 'آخر ما استُخدم هنا',
  fill: 'ملء',
};

export type MenuLanguage = 'en' | 'ar';

export function t(language: MenuLanguage, key: keyof typeof en, values: Record<string, string | number> = {}): string {
  const table: Record<keyof typeof en, string> = language === 'ar' ? ar : en;
  return table[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}
