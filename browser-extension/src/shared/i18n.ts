import type { Language } from './messages';

export const en = {
  brand: 'Qafl Browser', settings: 'Settings', connection: 'Connection',
  connected: 'Connected', disconnected: 'Disconnected', locked: 'Locked', unpaired: 'Unpaired',
  lock: 'Lock vault', unlock: 'Unlock Qafl', retry: 'Retry', reconnect: 'Reconnect',
  pair: 'Connect to Qafl', disconnect: 'Disconnect', vaultId: 'Pairing ID',
  logins: 'Logins', generator: 'Generator', search: 'Search logins', fill: 'Fill',
  username: 'Username', loginTitle: 'Title', password: 'Password', copyPassword: 'Copy password', copyOtp: 'Copy 2FA',
  copied: 'Copied', expired: 'Expired', copy: 'Copy', editInDesktop: 'You can rename the entry in Qafl Desktop after saving.',
  disconnectedHint: 'Open Qafl Desktop and enable Browser Integration in Settings. Then try reconnecting.',
  unpairedHint: 'Pair this browser with Qafl Desktop to access your vault.',
  lockedHint: 'Unlock your vault in Qafl Desktop to see matching logins.',
  empty: 'No logins for this site', emptyHint: 'Qafl can offer to save a login the next time you sign in.',
  noResults: 'No logins match your search', unsupported: 'This page does not support autofill.',
  generate: 'Generate password', strongPassword: 'Generate strong password', regenerate: 'Regenerate',
  fillPage: 'Fill on page', length: 'Length', characterSets: 'Character sets', avoidAmbiguous: 'Avoid ambiguous characters',
  strength1: 'Weak', strength2: 'Fair', strength3: 'Good', strength4: 'Strong', strength5: 'Very strong',
  entropy: '{bits} bits of entropy', fillError: 'Could not fill. Focus a matching field and try again.',
  error: 'Could not complete the request. Try again.', loading: 'Connecting to Qafl…', finding: 'Looking for logins…',
  theme: 'Theme', system: 'System', light: 'Warm Light', dark: 'Night Dark',
  language: 'Language', english: 'English', arabic: 'العربية',
  appearance: 'Appearance & language', autofill: 'Autofill & passkeys',
  inlineIcon: 'Show inline Qafl icon', saveLogins: 'Offer to save & update logins',
  otp: 'Autofill 2FA codes', passkeys: 'Enable passkeys', autoSubmit: 'Auto-submit after fill',
  autoSubmitHint: 'On same-origin sign-in forms, filling can also submit the form.',
  neverAsk: 'Never-ask sites', noExclusions: 'You have no excluded sites.', remove: 'Remove',
  removeSite: 'Remove {site}', save: 'Save login', update: 'Update password',
  dismiss: 'Not now', never: 'Never for this site', reveal: 'Reveal password', hide: 'Hide password',
  unavailable: 'No saved login is available on this page.', keyboard: 'Use arrow keys to select and Enter to fill.',
  otpCountdown: '2FA refreshes in {seconds}s', openQafl: 'Open Qafl autofill',
  saveSuccess: 'Login saved', working: 'Working…',
};

export const ar: Record<keyof typeof en, string> = {
  brand: 'قفل للمتصفح', settings: 'الإعدادات', connection: 'الاتصال',
  connected: 'متصل', disconnected: 'غير متصل', locked: 'الخزنة مقفلة', unpaired: 'غير مقترن',
  lock: 'قفل الخزنة', unlock: 'فتح قفل', retry: 'إعادة المحاولة', reconnect: 'إعادة الاتصال',
  pair: 'الاتصال بقفل', disconnect: 'قطع الاتصال', vaultId: 'معرّف الاقتران',
  logins: 'بيانات الدخول', generator: 'مولّد كلمات المرور', search: 'البحث في بيانات الدخول', fill: 'تعبئة',
  username: 'اسم المستخدم', loginTitle: 'العنوان', password: 'كلمة المرور', copyPassword: 'نسخ كلمة المرور', copyOtp: 'نسخ رمز التحقق',
  copied: 'تم النسخ', expired: 'منتهية الصلاحية', copy: 'نسخ', editInDesktop: 'يمكنك إعادة تسمية السجل في تطبيق قفل بعد الحفظ.',
  disconnectedHint: 'افتح تطبيق قفل وفعّل تكامل المتصفح من الإعدادات، ثم أعد المحاولة.',
  unpairedHint: 'اقرن هذا المتصفح بتطبيق قفل للوصول إلى خزنتك.',
  lockedHint: 'افتح الخزنة في تطبيق قفل لعرض بيانات الدخول المطابقة.',
  empty: 'لا توجد بيانات دخول لهذا الموقع', emptyHint: 'يمكن لقفل اقتراح الحفظ عند تسجيل الدخول في المرة القادمة.',
  noResults: 'لا توجد نتائج مطابقة للبحث', unsupported: 'لا تدعم هذه الصفحة التعبئة التلقائية.',
  generate: 'إنشاء كلمة مرور', strongPassword: 'إنشاء كلمة مرور قوية', regenerate: 'إنشاء من جديد',
  fillPage: 'تعبئة في الصفحة', length: 'الطول', characterSets: 'مجموعات المحارف', avoidAmbiguous: 'استبعاد المحارف المتشابهة',
  strength1: 'ضعيفة', strength2: 'مقبولة', strength3: 'جيدة', strength4: 'قوية', strength5: 'قوية جدًا',
  entropy: '{bits} بت من العشوائية', fillError: 'تعذّرت التعبئة. حدّد حقلًا مناسبًا وحاول مجددًا.',
  error: 'تعذّر إكمال الطلب. حاول مجددًا.', loading: 'جارٍ الاتصال بقفل…', finding: 'جارٍ البحث عن بيانات الدخول…',
  theme: 'المظهر', system: 'النظام', light: 'فاتح دافئ', dark: 'ليلي',
  language: 'اللغة', english: 'English', arabic: 'العربية',
  appearance: 'المظهر واللغة', autofill: 'التعبئة التلقائية ومفاتيح المرور',
  inlineIcon: 'إظهار أيقونة قفل بجوار الحقول', saveLogins: 'اقتراح حفظ بيانات الدخول وتحديثها',
  otp: 'تعبئة رموز التحقق تلقائيًا', passkeys: 'تمكين مفاتيح المرور', autoSubmit: 'الإرسال التلقائي بعد التعبئة',
  autoSubmitHint: 'يمكن أيضًا إرسال نماذج تسجيل الدخول بعد تعبئتها إذا كانت وجهتها من المصدر نفسه.',
  neverAsk: 'المواقع المستثناة من الحفظ', noExclusions: 'لا توجد مواقع مستثناة.', remove: 'إزالة',
  removeSite: 'إزالة {site}', save: 'حفظ بيانات الدخول', update: 'تحديث كلمة المرور',
  dismiss: 'ليس الآن', never: 'عدم السؤال لهذا الموقع', reveal: 'إظهار كلمة المرور', hide: 'إخفاء كلمة المرور',
  unavailable: 'لا توجد بيانات دخول محفوظة لهذه الصفحة.', keyboard: 'استخدم مفاتيح الأسهم للاختيار وEnter للتعبئة.',
  otpCountdown: 'يتجدد رمز التحقق خلال {seconds} ث', openQafl: 'فتح قائمة التعبئة من قفل',
  saveSuccess: 'تم حفظ بيانات الدخول', working: 'جارٍ التنفيذ…',
};

export type MessageKey = keyof typeof en;

export function translate(language: Language, key: MessageKey, values: Record<string, string | number> = {}): string {
  return (language === 'ar' ? ar : en)[key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}
