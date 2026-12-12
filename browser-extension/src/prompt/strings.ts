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
  saveForSite: 'Save login for {site}?',
  updateForUser: 'Update password for {username}?',
  username: 'Username',
  password: 'Password',
  currentPassword: 'Current password',
  newPassword: 'New password',
  folder: 'Folder',
  title: 'Title',
  save: 'Save',
  update: 'Update',
  notNow: 'Not now',
  more: 'More actions',
  neverForSite: 'Never for this site',
  reveal: 'Reveal password',
  hide: 'Hide password',
  error: 'Could not complete the request. Try again.',
  promptLabel: 'Qafl save login prompt',
  saveTo: 'Save to',
  saveAsNew: 'A new login',
  updateItem: 'Update {title} ({username})',
  addAccount: 'Add {username} to the new login for {site}?',
};

export const ar: Record<keyof typeof en, string> = {
  saveForSite: 'حفظ بيانات الدخول لـ{site}؟',
  updateForUser: 'تحديث كلمة المرور لـ{username}؟',
  username: 'اسم المستخدم',
  password: 'كلمة المرور',
  currentPassword: 'كلمة المرور الحالية',
  newPassword: 'كلمة المرور الجديدة',
  folder: 'المجلد',
  title: 'العنوان',
  save: 'حفظ',
  update: 'تحديث',
  notNow: 'ليس الآن',
  more: 'إجراءات إضافية',
  neverForSite: 'عدم السؤال لهذا الموقع',
  reveal: 'إظهار كلمة المرور',
  hide: 'إخفاء كلمة المرور',
  error: 'تعذّر إكمال الطلب. حاول مجددًا.',
  promptLabel: 'نافذة حفظ قفل',
  saveTo: 'الحفظ في',
  saveAsNew: 'بيانات دخول جديدة',
  updateItem: 'تحديث {title} ({username})',
  addAccount: 'إضافة {username} إلى بيانات الدخول الجديدة لـ{site}؟',
};

export type PromptLanguage = 'en' | 'ar';

export function t(language: PromptLanguage, key: keyof typeof en, values: Record<string, string | number> = {}): string {
  const table: Record<keyof typeof en, string> = language === 'ar' ? ar : en;
  return table[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}
