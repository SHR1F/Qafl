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
  saveQuestion: 'Save this login?',
  newPasswordFor: 'New password for {title}?',
  whichAccount: 'Which account changed?',
  addAccount: 'Add {username} to {title}?',
  username: 'Username',
  password: 'Password',
  folder: 'Folder',
  topLevel: 'Top level',
  save: 'Save',
  update: 'Update',
  add: 'Add',
  notNow: 'Not now',
  neverHere: 'Never here',
  updateInstead: 'Update a saved login instead',
  secondAccount: 'Save as a second account',
  secondAccountHint: 'If this is another person’s login',
  neither: 'None of these: save a new login',
  noUsername: 'No username',
  oldStays: 'The old password stays in the item’s history.',
  saved: 'Saved',
  savedIn: 'Saved in {vault}',
  undo: 'Undo',
  appAsks: 'Qafl asks first, in its own window.',
  undoneNew: 'Undone: it is out of the vault',
  undoneUpdate: 'Undone: the old password is back',
  undoFailed: 'Not undone. It is still in the vault',
  notSavedYet: 'Not saved yet',
  keptHere: 'The vault is locked. Qafl keeps this login here and saves it when you open the vault.',
  openVault: 'Open the vault',
  dropIt: 'Drop it',
  stillLocked: 'The vault is still locked.',
  neverDone: 'Qafl will not ask on {site} again',
  reveal: 'Show password',
  hide: 'Hide password',
  error: 'Not saved. Check that the vault is open, then try again.',
  neverError: 'That did not work. Try again.',
  promptLabel: 'Save this login in Qafl',
};

export const ar: Record<keyof typeof en, string> = {
  saveQuestion: 'هل تحفظ بيانات الدخول هذه؟',
  newPasswordFor: 'كلمة مرور جديدة لـ {title}؟',
  whichAccount: 'أي حساب تغيّرت كلمة مروره؟',
  addAccount: 'هل تضيف {username} إلى {title}؟',
  username: 'اسم المستخدم',
  password: 'كلمة المرور',
  folder: 'المجلد',
  topLevel: 'المستوى الأعلى',
  save: 'حفظ',
  update: 'تحديث',
  add: 'إضافة',
  notNow: 'ليس الآن',
  neverHere: 'أبدًا هنا',
  updateInstead: 'تحديث بيانات محفوظة بدلًا من ذلك',
  secondAccount: 'الحفظ كحساب ثانٍ',
  secondAccountHint: 'إن كانت لشخص آخر',
  neither: 'ليس أيًا منها: حفظ بيانات جديدة',
  noUsername: 'بلا اسم مستخدم',
  oldStays: 'تبقى كلمة المرور القديمة في سجل العنصر.',
  saved: 'تم الحفظ',
  savedIn: 'حُفظت في {vault}',
  undo: 'تراجع',
  appAsks: 'يسألك قفل أولًا في نافذته.',
  undoneNew: 'تم التراجع، وخرجت من الخزنة',
  undoneUpdate: 'تم التراجع، وعادت كلمة المرور القديمة',
  undoFailed: 'لم يتم التراجع، وما زالت في الخزنة',
  notSavedYet: 'لم تُحفظ بعد',
  keptHere: 'الخزنة مقفلة. يحتفظ قفل ببيانات الدخول هنا ويحفظها عندما تفتح الخزنة.',
  openVault: 'افتح الخزنة',
  dropIt: 'تجاهلها',
  stillLocked: 'الخزنة ما زالت مقفلة.',
  neverDone: 'لن يسألك قفل على {site} ثانية',
  reveal: 'إظهار كلمة المرور',
  hide: 'إخفاء كلمة المرور',
  error: 'لم تُحفظ. تأكّد أن الخزنة مفتوحة ثم حاول ثانية.',
  neverError: 'لم ينجح ذلك. حاول ثانية.',
  promptLabel: 'حفظ بيانات الدخول في قفل',
};

export type PromptLanguage = 'en' | 'ar';

export function t(language: PromptLanguage, key: keyof typeof en, values: Record<string, string | number> = {}): string {
  const table: Record<keyof typeof en, string> = language === 'ar' ? ar : en;
  return table[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}
