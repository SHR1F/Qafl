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

export type FieldKind = 'username' | 'password' | 'new-password' | 'otp';

export interface Classification {
  kind: FieldKind;
  score: number;
}

export interface FieldScore {
  kind?: FieldKind;
  score: number;
  blocked: boolean;
}

export const CLASSIFY_THRESHOLD = 25;

const USER_TOKENS = new Set([
  'user', 'username', 'userid', 'login', 'logon', 'signin', 'identifier', 'loginname', 'loginid',
  'email', 'mail', 'courriel', 'utilisateur', 'identifiant', 'benutzer', 'benutzername',
  'anmeldename', 'usuario', 'correio', 'correo', 'kullanici', 'kullaniciadi', 'eposta',
  'utilizador', 'memberid', 'accountid', 'customerid', 'handle', 'الدخول', 'المستخدم',
  'البريد', 'دخول', 'مستخدم',
]);
const USER_PHRASES = [
  'username', 'userid', 'loginid', 'emailaddress', 'nombredeusuario', 'correoelectronico',
  'اسمالمستخدم', 'البريدالالكتروني', 'تسجيلالدخول', 'benutzername', 'anmeldename',
  'kullaniciadi', 'nomdutilisateur',
];

const PASS_TOKENS = new Set([
  'password', 'passwd', 'pwd', 'pass', 'passe', 'passwort', 'kennwort', 'contrasena', 'clave',
  'senha', 'parola', 'sifre', 'palavra', 'المرور',
]);
const PASS_PHRASES = [
  'password', 'motdepasse', 'كلمةالمرور', 'passwort', 'kennwort', 'contrasena', 'sifre', 'senha',
  'palavrapasse', 'parola',
];

const NEW_TOKENS = new Set([
  'new', 'neues', 'neuen', 'neuer', 'neu', 'nuevo', 'nueva', 'novo', 'nova', 'yeni', 'nouveau',
  'nouvelle', 'جديد', 'الجديدة', 'الجديد',
]);
const NEW_PHRASES = [
  'newpassword', 'passwordnew', 'neuespasswort', 'nuevacontrasena', 'contrasenanueva', 'novasenha',
  'yeniparola', 'yenififre', 'nouveaumotdepasse', 'كلمةالمرورالجديد',
];
const CONFIRM_TOKENS = new Set([
  'confirm', 'confirmation', 'confirmar', 'confirmacion', 'confirme', 'repeat', 'repetir',
  'retype', 'again', 'wiederholen', 'bestaetigen', 'erneut', 'bestatigen', 'nuevamente',
  'novamente', 'confirmacao', 'yeniden', 'dogrula', 'onay', 'تاكيد', 'تأكيد', 'تكرار', 'اعاده',
  'إعادة',
]);
const CONFIRM_PHRASES = [
  'confirmpassword', 'passwordconfirm', 'passwortwiederholen', 'passwordagain', 'confirm',
  'wiederhol', 'تأكيدكلمةالمرور',
];

const OTP_TOKENS = new Set([
  'otp', 'totp', '2fa', 'mfa', 'onetime', 'authenticator', 'authcode', 'smscode', 'verification',
  'رمز', 'التحقق',
]);
const OTP_PHRASES = [
  'otpcode', 'totpcode', '2facode', 'mfcode', 'onetimecode', 'onetimepassword', 'onetime',
  'verificationcode', 'securitycode', 'authcode', 'authenticator', 'smscode', 'tfacode',
  'codedeverification', 'codigodeverificacion', 'verifizierungscode', 'bestatigungscode',
  'codigodeverificacao', 'dogrulamakodu', 'رمزالتحقق',
];
const CODE_TOKENS = new Set(['code', 'codigo', 'kode', 'kod', 'كود']);
const PIN_TOKENS = new Set(['pin']);

const SEARCH_TOKENS = new Set([
  'search', 'suchen', 'suche', 'suchfeld', 'recherche', 'busqueda', 'buscar', 'arama', 'ara',
  'procurar', 'بحث',
]);
const NEWSLETTER_TOKENS = new Set([
  'newsletter', 'subscribe', 'subscription', 'abonnieren', 'abonnez', 'boletin', 'boletim',
  'suscribirse', 'suscripcion', 'abonnement', 'bulten', 'inscrever', 'اشترك', 'النشرة', 'نشرة',
]);
const COUPON_TOKENS = new Set([
  'coupon', 'cupom', 'promo', 'voucher', 'gutschein', 'rabatt', 'discount', 'descuento', 'remise',
  'indirim', 'desconto', 'promocode',
]);
const COUPON_PHRASES = [
  'couponcode', 'promocode', 'gutscheincode', 'rabattcode', 'cupomdedesconto',
  'codigodedescuento', 'codigopromocional',
];
const PAYMENT_TOKENS = new Set([
  'creditcard', 'kreditkarte', 'tarjeta', 'karte', 'card', 'cartaodecredito', 'cartao',
  'zahlungskarte', 'cardholder', 'cvc', 'cvv', 'expiry', 'vencimiento', 'validade',
]);
const PAYMENT_PHRASES = [
  'creditcard', 'cardnumber', 'nameoncard', 'cardholder', 'ccnumber', 'karteninhaber',
  'numerotarjeta', 'kartnumarasi', 'cartaodecredito', 'tarjetadecredito',
];
const ADDRESS_STRONG_TOKENS = new Set([
  'street', 'strasse', 'city', 'stadt', 'ville', 'ciudad', 'cidade', 'sehir', 'postal', 'postcode',
  'zipcode', 'plz', 'postleitzahl', 'zip', 'state', 'province', 'country', 'land', 'pais',
  'مدينة', 'شارع', 'دولة',
]);
const ADDRESS_STRONG_PHRASES = ['streetaddress', 'postalcode', 'codigopostal', 'الرمزالبريدي', 'addressline'];
const ADDRESS_WEAK_TOKENS = new Set([
  'address', 'adresse', 'direccion', 'endereco', 'adres', 'عنوان',
]);
const CAPTCHA_TOKENS = new Set(['captcha', 'recaptcha', 'hcaptcha', 'robot', 'روبوت', 'كابتشا']);
const CAPTCHA_PHRASES = ['captcha', 'notarobot', 'iamnotarobot'];
const PHONE_TOKENS = new Set([
  'phone', 'phonenumber', 'telefon', 'telefono', 'telefone', 'handy', 'mobil', 'هاتف', 'جوال',
  'telefonnummer', 'handynummer',
]);
const PHONE_PHRASES = ['phonenumber', 'telefonnummer', 'numerodetelefono', 'رقمالهاتف'];

function normalise(value: string): string {
  return value.toLowerCase()
    .replace(/ß/g, 'ss').replace(/ı/g, 'i').replace(/æ/g, 'ae').replace(/œ/g, 'oe')
    .replace(/ø/g, 'o').replace(/đ/g, 'd')
    .normalize('NFD').replace(/[\u0300-\u036f]/g, '')
    .replace(/[\u0640\u064b-\u065f\u0670]/g, '')
    .replace(/[^a-z0-9\u0600-\u06ff]+/g, ' ')
    .trim();
}

function camelSplit(value: string): string {
  return value.replace(/([a-z0-9])([A-Z])/g, '$1 $2').replace(/([A-Z]+)([A-Z][a-z])/g, '$1 $2');
}

interface HintSet {
  compact: string;
  tokens: Set<string>;
}

function hintSet(parts: string[]): HintSet {
  const spaced = normalise(parts.filter(Boolean).join(' '));
  return { compact: spaced.replace(/ /g, ''), tokens: new Set(spaced.split(' ').filter(Boolean)) };
}

function hits(set: HintSet, tokens: Set<string>, phrases: string[]): boolean {
  for (const token of tokens) if (set.tokens.has(token)) return true;
  for (const phrase of phrases) if (set.compact.includes(phrase)) return true;
  return false;
}

function strongHintParts(input: HTMLInputElement): string[] {
  const parts = [camelSplit(input.name), camelSplit(input.id), camelSplit(input.className ?? ''),
    input.getAttribute('aria-label') ?? '', input.placeholder ?? '', input.title ?? ''];
  for (const label of input.labels ?? []) parts.push(label.textContent ?? '');
  const labelledBy = input.getAttribute('aria-labelledby');
  if (labelledBy) {
    const root = input.getRootNode() as Document | ShadowRoot;
    for (const id of labelledBy.split(/\s+/).filter(Boolean)) {
      parts.push(root.getElementById?.(id)?.textContent ?? '');
    }
  }
  return parts;
}

function rowHintParts(input: HTMLInputElement): string[] {
  const container = input.closest('tr, li') ?? input.parentElement;
  if (!container || container instanceof HTMLFormElement || container === input.ownerDocument.body
    || container === input.ownerDocument.documentElement) return [];
  const text = (container.textContent ?? '').replace(/\s+/g, ' ').trim().slice(0, 200);
  return text ? [text] : [];
}

export function numericish(input: HTMLInputElement): boolean {
  const mode = (input.getAttribute('inputmode') ?? input.inputMode ?? '').toLowerCase();
  return mode === 'numeric' || mode === 'decimal' || input.type === 'tel' || input.type === 'number'
    || /\d|0-9/.test(input.pattern ?? '');
}

export function scoreField(input: HTMLInputElement): FieldScore {
  const type = input.type;
  const autocompleteTokens = (input.getAttribute('autocomplete') ?? '').toLowerCase()
    .split(/\s+/).filter(Boolean);
  const hasAc = (token: string) => autocompleteTokens.includes(token);
  const acCc = autocompleteTokens.some(token => token.startsWith('cc-'));
  const acUsername = hasAc('username');
  const acEmail = hasAc('email');
  const acCurrent = hasAc('current-password');
  const acNew = hasAc('new-password');
  const acOtp = hasAc('one-time-code');

  const strong = hintSet(strongHintParts(input));
  const row = hintSet(rowHintParts(input));

  const userStrong = hits(strong, USER_TOKENS, USER_PHRASES);
  const passStrong = hits(strong, PASS_TOKENS, PASS_PHRASES);
  const otpStrong = hits(strong, OTP_TOKENS, OTP_PHRASES);
  const genericStrong = hits(strong, CODE_TOKENS, []);
  const pinStrong = hits(strong, PIN_TOKENS, []);
  const newHitStrong = hits(strong, NEW_TOKENS, NEW_PHRASES);
  const confirmHitStrong = hits(strong, CONFIRM_TOKENS, CONFIRM_PHRASES);
  const isNewStrong = passStrong ? (newHitStrong || confirmHitStrong)
    : type === 'password' && (newHitStrong || confirmHitStrong);

  const userRow = hits(row, USER_TOKENS, USER_PHRASES);
  const passRow = hits(row, PASS_TOKENS, PASS_PHRASES);
  const otpRow = hits(row, OTP_TOKENS, OTP_PHRASES);
  const genericRow = hits(row, CODE_TOKENS, []);
  const newHitRow = hits(row, NEW_TOKENS, NEW_PHRASES);
  const confirmHitRow = hits(row, CONFIRM_TOKENS, CONFIRM_PHRASES);
  const newRowHint = passRow || passStrong ? (newHitRow || confirmHitRow)
    : type === 'password' && (newHitRow || confirmHitRow);
  const newRow = !isNewStrong && newRowHint;

  const searchHit = type === 'search' || hits(strong, SEARCH_TOKENS, []);
  const newsletterHit = hits(strong, NEWSLETTER_TOKENS, []);
  const couponHit = hits(strong, COUPON_TOKENS, COUPON_PHRASES);
  const paymentHit = acCc || hits(strong, PAYMENT_TOKENS, PAYMENT_PHRASES);
  const addressStrongHit = hits(strong, ADDRESS_STRONG_TOKENS, ADDRESS_STRONG_PHRASES);
  const addressWeakHit = hits(strong, ADDRESS_WEAK_TOKENS, []);
  const captchaHit = hits(strong, CAPTCHA_TOKENS, CAPTCHA_PHRASES);
  const phoneHit = hits(strong, PHONE_TOKENS, PHONE_PHRASES);
  const rowNegative = (hits(row, SEARCH_TOKENS, []) || hits(row, NEWSLETTER_TOKENS, [])) && !userStrong;

  let username = 0;
  let password = 0;
  let newPassword = 0;
  let otp = 0;

  if (type === 'email') username += 30;
  if (type === 'password') { password += 25; newPassword += 8; }
  if (type === 'tel') { username += 6; otp += 6; }
  if (type === 'text') username += 3;
  if (type === 'number') otp += 8;

  if (acUsername) username += 55;
  if (acEmail) username += 48;
  if (acCurrent) password += 60;
  if (acNew) newPassword += 60;
  if (acOtp) otp += 60;

  if (userStrong) username += 26;
  else if (userRow) username += 12;
  if (passStrong) password += isNewStrong ? 8 : 26;
  else if (passRow) password += newRow ? 4 : 12;
  if (isNewStrong) newPassword += 34;
  else if (newRow) newPassword += 16;
  if (otpStrong) otp += 26;
  else if (otpRow) otp += 14;
  if (genericStrong) otp += 12;
  else if (genericRow) otp += 6;
  if (pinStrong) otp += 18;
  if (type === 'password' && otpStrong) otp += 25;

  if (numericish(input)) {
    if (input.maxLength >= 4 && input.maxLength <= 8) otp += 26;
    else if (input.maxLength === 1) otp += 6;
    if (input.pattern && (genericStrong || otpStrong)) otp += 6;
  }

  if (passStrong || passRow) username -= 15;
  if (addressWeakHit && !userStrong) username -= 12;
  if (phoneHit && !userStrong && !acUsername && !acEmail) username -= 25;
  if (rowNegative) username -= 40;

  const suppressed = new Set<FieldKind>();
  if (paymentHit) { suppressed.add('username'); suppressed.add('password'); suppressed.add('new-password'); suppressed.add('otp'); }
  if (searchHit || newsletterHit) suppressed.add('username');
  if (couponHit || captchaHit) suppressed.add('otp');
  if (captchaHit) suppressed.add('username');
  if (addressStrongHit && !acEmail && !acUsername) suppressed.add('username');
  const blocked = paymentHit || searchHit || newsletterHit || couponHit || captchaHit
    || addressStrongHit || type === 'search';

  const allowed: FieldKind[] = [];
  if (['text', 'email', 'tel'].includes(type)) allowed.push('username');
  if (type === 'password' || type === 'text' && (passStrong || passRow || acCurrent || acNew)) {
    allowed.push('password', 'new-password');
  }
  if (['text', 'tel', 'number'].includes(type)
    || type === 'password' && (acOtp || otpStrong)) allowed.push('otp');

  const scores: Record<FieldKind, number> = { username, password, 'new-password': newPassword, otp };
  const priority: FieldKind[] = ['otp', 'new-password', 'password', 'username'];
  const candidates = allowed.filter(kind => !suppressed.has(kind))
    .map(kind => ({ kind, score: scores[kind], rank: priority.indexOf(kind) }))
    .sort((a, b) => b.score - a.score || a.rank - b.rank);
  const best = candidates[0];
  if (!best || best.score < CLASSIFY_THRESHOLD) return { score: best?.score ?? 0, blocked };
  return { kind: best.kind, score: best.score, blocked };
}

export function classifyField(input: HTMLInputElement): Classification | undefined {
  const scored = scoreField(input);
  return scored.kind ? { kind: scored.kind, score: scored.score } : undefined;
}
