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

/**
 * Per-language word tables for the field classifier and the login-outcome
 * watcher. Matching is language-agnostic: every table is merged, so a label
 * in any supported language scores the same way (pages often mix languages,
 * and the surface language is not reliably known to a content script).
 * Entries are matched token-wise where they are single words and as compact
 * substrings otherwise, which also covers unspaced CJK labels.
 */
export type LexiconLanguage = 'en' | 'ar' | 'fr' | 'de' | 'es' | 'pt' | 'it' | 'ru' | 'tr' | 'zh' | 'ja' | 'ko';
export type LexiconCategory =
  | 'username' | 'password' | 'newMarker' | 'confirmMarker' | 'otp' | 'code' | 'errors'
  | 'search' | 'newsletter' | 'payment' | 'coupon' | 'captcha'
  | 'addressStrong' | 'addressWeak' | 'phone' | 'nextButton';

export interface Lexicon {
  username: string[];
  password: string[];
  newMarker: string[];
  confirmMarker: string[];
  otp: string[];
  code: string[];
  errors: string[];
  search: string[];
  newsletter: string[];
  payment: string[];
  coupon: string[];
  captcha: string[];
  addressStrong: string[];
  addressWeak: string[];
  phone: string[];
  nextButton: string[];
}

const empty = (): Lexicon => ({
  username: [], password: [], newMarker: [], confirmMarker: [], otp: [], code: [], errors: [],
  search: [], newsletter: [], payment: [], coupon: [], captcha: [], addressStrong: [], addressWeak: [],
  phone: [], nextButton: [],
});

export const LEXICONS: Record<LexiconLanguage, Lexicon> = {
  en: {
    ...empty(),
    username: ['username', 'user name', 'user id', 'userid', 'login id', 'login', 'log in', 'sign in', 'email', 'email address', 'identifier', 'account', 'member id', 'customer id', 'account name', 'sign-in name', 'phone, email or username'],
    password: ['password', 'passwd', 'pass phrase', 'passphrase'],
    newMarker: ['new', 'create', 'choose a', 'set a'],
    confirmMarker: ['confirm', 'confirmation', 'repeat', 'retype', 'again', 'verify password'],
    otp: ['one-time code', 'one time code', 'verification code', 'security code', 'authenticator code', 'otp', 'totp', '2fa', 'mfa', 'auth code', 'sms code', 'authentication code', 'two-factor code', '6-digit code', 'verification number'],
    code: ['code'],
    errors: ['incorrect', 'wrong password', 'wrong', 'invalid password', 'invalid credentials', 'invalid', 'failed', 'failure', 'error', 'try again', 'does not match', 'unrecognised', 'unrecognized'],
    search: ['search', 'find'],
    newsletter: ['newsletter', 'subscribe', 'subscription', 'sign up for updates'],
    payment: ['credit card', 'card number', 'card holder', 'name on card', 'cc number', 'cvv', 'cvc', 'expiry', 'expiration'],
    coupon: ['coupon', 'coupon code', 'promo code', 'voucher', 'discount code'],
    captcha: ['captcha', 'not a robot', 'i am not a robot'],
    addressStrong: ['street address', 'street', 'city', 'postal code', 'postcode', 'zip code', 'zip', 'state', 'province', 'country'],
    addressWeak: ['address'],
    phone: ['phone', 'phone number', 'mobile number'],
    nextButton: ['sign in', 'log in', 'login', 'sign up', 'register', 'create account', 'continue', 'next', 'submit', 'verify', 'change password', 'save password', 'sign in with email', 'continue with email', 'log on', 'logon'],
  },
  ar: {
    ...empty(),
    username: ['اسم المستخدم', 'المستخدم', 'اسم الدخول', 'البريد الإلكتروني', 'البريد', 'تسجيل الدخول', 'دخول', 'الحساب', 'اسم الحساب', 'البريد الالكتروني'],
    password: ['كلمة المرور', 'المرور', 'كلمه المرور', 'كلمة السر', 'كلمه السر', 'الرقم السري', 'كلمة سر'],
    newMarker: ['جديد', 'الجديدة', 'الجديد', 'إنشاء', 'اختيار'],
    confirmMarker: ['تأكيد', 'تاكيد', 'تكرار', 'إعادة', 'اعاده'],
    otp: ['رمز التحقق', 'التحقق', 'رمز', 'كود التحقق', 'رمز التأكيد', 'كود التفعيل', 'رمز التفعيل', 'الرمز المرسل'],
    code: ['كود', 'رمز'],
    errors: ['غير صحيحة', 'غير صحيح', 'خاطئة', 'خاطئ', 'غير صالحة', 'فشل', 'خطأ', 'حاول مرة أخرى', 'لا يتطابق'],
    search: ['بحث', 'ابحث'],
    newsletter: ['النشرة البريدية', 'اشترك', 'اشتراك', 'النشرة'],
    payment: ['بطاقة ائتمان', 'رقم البطاقة', 'حامل البطاقة', 'رقم الطلب', 'تاريخ الانتهاء'],
    coupon: ['كود الخصم', 'رمز الخصم', 'قسيمة', 'كوبون'],
    captcha: ['كابتشا', 'لست روبوت', 'روبوت'],
    addressStrong: ['الشارع', 'المدينة', 'الرمز البريدي', 'الدولة', 'المحافظة'],
    addressWeak: ['العنوان'],
    phone: ['رقم الهاتف', 'الهاتف', 'الجوال', 'الهاتف المحمول', 'رقم الموبايل', 'الموبايل', 'رقم الجوال', 'رقم المحمول', 'المحمول'],
    nextButton: ['تسجيل الدخول', 'دخول', 'متابعة', 'متابعه', 'المتابعة', 'التالي', 'إنشاء حساب', 'تسجيل', 'تحقق', 'حفظ كلمة المرور', 'تغيير كلمة المرور', 'استمرار', 'الدخول', 'تسجيل دخول'],
  },
  fr: {
    ...empty(),
    username: ["nom d'utilisateur", 'utilisateur', 'identifiant', 'courriel', 'e-mail', 'email', 'adresse e-mail', 'connexion', 'compte'],
    password: ['mot de passe', 'passe'],
    newMarker: ['nouveau', 'nouvelle', 'créer', 'choisissez un'],
    confirmMarker: ['confirmation', 'confirmer', 'répéter', 'à nouveau'],
    otp: ['code de vérification', 'code de confirmation', 'authenticator', 'code otp'],
    code: ['code'],
    errors: ['incorrect', 'mot de passe incorrect', 'invalid', 'invalide', 'échoué', 'échec', 'erreur', 'réessayez', 'ne correspond pas'],
    search: ['recherche', 'rechercher'],
    newsletter: ['newsletter', 'bulletin', 'abonnement', 'abonnez-vous'],
    payment: ['carte de crédit', 'numéro de carte', 'titulaire de la carte', 'cvc', 'cvv', 'date expiration'],
    coupon: ['code promo', 'coupon', 'réduction', 'bon de réduction'],
    captcha: ['captcha', 'pas un robot'],
    addressStrong: ['rue', 'ville', 'code postal', 'pays', 'adresse postale'],
    addressWeak: ['adresse'],
    phone: ['téléphone', 'numéro de téléphone', 'mobile'],
    nextButton: ['se connecter', 'connexion', 'continuer', 'suivant', "s'inscrire", 'créer un compte', 'valider', 'enregistrer le mot de passe', 'changer le mot de passe'],
  },
  de: {
    ...empty(),
    username: ['benutzername', 'benutzer', 'anmeldename', 'benutzername oder e-mail', 'e-mail', 'email', 'anmeldung', 'konto', 'kennung'],
    password: ['passwort', 'kennwort'],
    newMarker: ['neues', 'neuen', 'neu', 'neuer', 'erstellen', 'wählen sie ein'],
    confirmMarker: ['wiederholen', 'bestätigen', 'erneut', 'bestatigen'],
    otp: ['verifizierungscode', 'bestätigungscode', 'einmalcode', 'authenticator-code', 'otp'],
    code: ['code'],
    errors: ['falsch', 'falsches passwort', 'ungültig', 'ungultig', 'fehler', 'fehlgeschlagen', 'versuchen sie es erneut', 'stimmt nicht'],
    search: ['suche', 'suchen', 'suchfeld'],
    newsletter: ['newsletter', 'abonnieren', 'abonnement', 'rundbrief'],
    payment: ['kreditkarte', 'kartennummer', 'karteninhaber', 'zahlungskarte', 'ablaufdatum', 'cvc', 'cvv'],
    coupon: ['gutscheincode', 'gutschein', 'rabattcode', 'rabatt'],
    captcha: ['captcha', 'kein roboter'],
    addressStrong: ['straße', 'strasse', 'stadt', 'postleitzahl', 'plz', 'land', 'bundesland'],
    addressWeak: ['adresse', 'anschrift'],
    phone: ['telefonnummer', 'telefon', 'handynummer', 'mobilnummer'],
    nextButton: ['anmelden', 'weiter', 'fortfahren', 'registrieren', 'konto erstellen', 'absenden', 'passwort ändern', 'passwort speichern'],
  },
  es: {
    ...empty(),
    username: ['nombre de usuario', 'usuario', 'correo electrónico', 'correo', 'identificador', 'iniciar sesión', 'cuenta', 'nombre', 'e-mail', 'email', 'correo electronico'],
    password: ['contraseña', 'contrasena', 'clave'],
    newMarker: ['nuevo', 'nueva', 'crear', 'elige una'],
    confirmMarker: ['confirmar', 'confirmación', 'repetir', 'nuevamente', 'otra vez'],
    otp: ['código de verificación', 'codigo de verificacion', 'código otp', 'código de seguridad'],
    code: ['código', 'codigo'],
    errors: ['incorrecta', 'incorrecto', 'contraseña incorrecta', 'inválida', 'invalido', 'error', 'falló', 'fallo', 'inténtalo de nuevo', 'no coincide'],
    search: ['búsqueda', 'buscar', 'busqueda'],
    newsletter: ['boletín', 'suscribirse', 'suscripción', 'newsletter'],
    payment: ['tarjeta de crédito', 'número de tarjeta', 'titular de la tarjeta', 'vencimiento', 'cvv', 'cvc'],
    coupon: ['código promocional', 'cupón', 'descuento', 'código de descuento'],
    captcha: ['captcha', 'no soy un robot'],
    addressStrong: ['calle', 'ciudad', 'código postal', 'país', 'provincia'],
    addressWeak: ['dirección', 'direccion'],
    phone: ['teléfono', 'número de teléfono', 'telefono', 'móvil'],
    nextButton: ['iniciar sesión', 'entrar', 'continuar', 'siguiente', 'registrarse', 'crear cuenta', 'enviar', 'guardar contraseña', 'cambiar contraseña'],
  },
  pt: {
    ...empty(),
    username: ['nome de usuário', 'usuário', 'utilizador', 'e-mail', 'email', 'correio eletrônico', 'identificador', 'entrar', 'conta'],
    password: ['senha', 'palavra-passe', 'palavra passe'],
    newMarker: ['nova', 'novo', 'criar', 'escolha uma'],
    confirmMarker: ['confirmar', 'confirmação', 'repetir', 'novamente', 'outra vez'],
    otp: ['código de verificação', 'codigo de verificacao', 'código otp', 'código de segurança'],
    code: ['código', 'codigo'],
    errors: ['incorreta', 'incorreto', 'senha incorreta', 'inválida', 'invalido', 'erro', 'falhou', 'tente novamente', 'não corresponde'],
    search: ['pesquisar', 'busca', 'procurar'],
    newsletter: ['newsletter', 'boletim', 'assinar', 'inscrever'],
    payment: ['cartão de crédito', 'número do cartão', 'titular do cartão', 'validade', 'cvv', 'cvc'],
    coupon: ['cupom de desconto', 'cupom', 'código promocional', 'desconto'],
    captcha: ['captcha', 'não sou um robô'],
    addressStrong: ['rua', 'cidade', 'código postal', 'país', 'estado'],
    addressWeak: ['endereço', 'endereco'],
    phone: ['telefone', 'número de telefone', 'telemóvel', 'celular'],
    nextButton: ['entrar', 'continuar', 'próximo', 'registrar', 'criar conta', 'enviar', 'salvar senha', 'alterar senha'],
  },
  it: {
    ...empty(),
    username: ['nome utente', 'utente', 'nome utente o e-mail', 'e-mail', 'email', 'identificativo', 'accedi', 'account', 'account id'],
    password: ['password', 'parola'],
    newMarker: ['nuova', 'nuovo', 'crea', 'scegli una'],
    confirmMarker: ['conferma', 'confermare', 'ripeti', 'di nuovo'],
    otp: ['codice di verifica', 'codice otp', 'codice di sicurezza', 'codice una tantum'],
    code: ['codice'],
    errors: ['errata', 'errato', 'password errata', 'non valida', 'invalido', 'errore', 'non riuscito', 'riprova', 'non corrisponde'],
    search: ['cerca', 'ricerca', 'cercare'],
    newsletter: ['newsletter', 'iscriviti', 'iscrizione', 'bollettino'],
    payment: ['carta di credito', 'numero della carta', 'intestatario della carta', 'scadenza', 'cvv', 'cvc'],
    coupon: ['codice sconto', 'coupon', 'sconto', 'buono sconto'],
    captcha: ['captcha', 'non sono un robot'],
    addressStrong: ['via', 'città', 'codice postale', 'cap', 'paese', 'provincia'],
    addressWeak: ['indirizzo'],
    phone: ['telefono', 'numero di telefono', 'cellulare', 'mobile'],
    nextButton: ['accedi', 'continua', 'avanti', 'registrati', 'crea account', 'invia', 'salva password', 'cambia password'],
  },
  ru: {
    ...empty(),
    username: ['имя пользователя', 'пользователь', 'логин', 'адрес электронной почты', 'электронная почта', 'email', 'идентификатор', 'телефон или email', 'почта'],
    password: ['пароль'],
    newMarker: ['новый', 'новый пароль', 'создать', 'задайте'],
    confirmMarker: ['подтверждение', 'подтвердите', 'повторите', 'ещё раз', 'повтор'],
    otp: ['код подтверждения', 'код проверки', 'одноразовый код', 'код otp'],
    code: ['код'],
    errors: ['неверный', 'неправильный', 'пароль неверный', 'ошибка', 'не удалось', 'попробуйте снова', 'не совпадает', 'недействителен'],
    search: ['поиск', 'найти'],
    newsletter: ['рассылка', 'подписаться', 'подписка', 'новости'],
    payment: ['кредитная карта', 'номер карты', 'держатель карты', 'срок действия', 'cvv', 'cvc'],
    coupon: ['промокод', 'купон', 'скидка', 'код скидки'],
    captcha: ['капча', 'я не робот', 'проверка'],
    addressStrong: ['улица', 'город', 'почтовый индекс', 'страна', 'область'],
    addressWeak: ['адрес'],
    phone: ['телефон', 'номер телефона', 'мобильный'],
    nextButton: ['войти', 'продолжить', 'далее', 'зарегистрироваться', 'создать аккаунт', 'отправить', 'сохранить пароль', 'сменить пароль'],
  },
  tr: {
    ...empty(),
    username: ['kullanıcı adı', 'kullanıcı', 'kullanici adi', 'e-posta', 'eposta', 'kimlik', 'giriş', 'hesap'],
    password: ['şifre', 'parola'],
    newMarker: ['yeni', 'oluştur', 'yeni bir'],
    confirmMarker: ['onayla', 'doğrula', 'tekrar', 'yeniden', 'onay'],
    otp: ['doğrulama kodu', 'dogrulama kodu', 'tek kullanımlık kod', 'otp kodu'],
    code: ['kod'],
    errors: ['yanlış', 'hatalı', 'şifre yanlış', 'geçersiz', 'hata', 'başarısız', 'tekrar deneyin', 'eşleşmiyor'],
    search: ['ara', 'arama', 'bul'],
    newsletter: ['bülten', 'abone ol', 'abonelik', 'haber bülteni'],
    payment: ['kredi kartı', 'kart numarası', 'kart sahibi', 'son kullanma', 'cvv', 'cvc'],
    coupon: ['indirim kodu', 'kupon', 'promosyon', 'indirim'],
    captcha: ['captcha', 'robot değilim'],
    addressStrong: ['sokak', 'şehir', 'posta kodu', 'ülke', 'il'],
    addressWeak: ['adres'],
    phone: ['telefon', 'telefon numarası', 'cep telefonu'],
    nextButton: ['giriş yap', 'devam', 'ileri', 'kaydol', 'kayıt ol', 'hesap oluştur', 'gönder', 'şifreyi kaydet', 'şifreyi değiştir', 'giriş', 'oturum aç'],
  },
  zh: {
    ...empty(),
    username: ['用户名', '用户', '登录名', '电子邮件', '邮箱', '账号', '账户', '帳號', '使用者名稱', '帐号', '登入', '手機號碼'],
    password: ['密码', '密碼'],
    newMarker: ['新密码', '新的', '创建', '设置'],
    confirmMarker: ['确认密码', '确认', '再次输入', '重复'],
    otp: ['验证码', '验证代码', '一次性代码', '短信验证码', '驗證碼', '动态码'],
    code: ['代码', '验证码'],
    errors: ['不正确', '错误', '密码错误', '无效', '失败', '请重试', '不匹配'],
    search: ['搜索', '查找'],
    newsletter: ['订阅', '通讯', '邮件订阅'],
    payment: ['信用卡', '卡号', '持卡人', '有效期', 'cvv'],
    coupon: ['优惠码', '优惠券', '折扣码'],
    captcha: ['验证码', '我不是机器人', '人机验证'],
    addressStrong: ['街道', '城市', '邮政编码', '国家', '省份'],
    addressWeak: ['地址'],
    phone: ['电话号码', '手机号', '电话'],
    nextButton: ['登录', '继续', '下一页', '下一步', '注册', '创建账户', '提交', '保存密码', '更改密码', '登入'],
  },
  ja: {
    ...empty(),
    username: ['ユーザー名', 'ユーザー', 'ログイン名', 'メールアドレス', 'メール', 'アカウント', 'ログインID', 'ユーザーID'],
    password: ['パスワード'],
    newMarker: ['新しいパスワード', '新しい', '作成', '設定'],
    confirmMarker: ['パスワードを確認', '確認', '再入力', '繰り返し'],
    otp: ['認証コード', '確認コード', 'ワンタイムコード', 'セキュリティコード'],
    code: ['コード'],
    errors: ['正しくありません', '間違い', '誤り', 'パスワードが違います', '無効', '失敗', '再試行', '一致しません'],
    search: ['検索', '探す'],
    newsletter: ['ニュースレター', '購読', 'メルマガ'],
    payment: ['クレジットカード', 'カード番号', 'カード名義', '有効期限', 'cvv'],
    coupon: ['クーポンコード', 'クーポン', '割引コード'],
    captcha: ['キャプチャ', '私はロボットではありません', '認証'],
    addressStrong: ['住所', '市区町村', '郵便番号', '国', '都道府県'],
    addressWeak: ['アドレス'],
    phone: ['電話番号', '電話', '携帯'],
    nextButton: ['ログイン', '続ける', '次へ', '登録', 'アカウント作成', '送信', 'パスワードを保存', 'パスワードを変更'],
  },
  ko: {
    ...empty(),
    username: ['사용자 이름', '사용자', '아이디', '이메일', '이메일 주소', '계정', '로그인 이름', '아이디 또는 이메일'],
    password: ['비밀번호'],
    newMarker: ['새 비밀번호', '새로운', '만들기', '설정'],
    confirmMarker: ['비밀번호 확인', '확인', '다시 입력', '반복'],
    otp: ['인증 코드', '일회용 코드', '확인 코드', '보안 코드'],
    code: ['코드'],
    errors: ['잘못되었습니다', '틀림', '비밀번호가 올바르지 않습니다', '유효하지 않습니다', '오류', '실패', '다시 시도', '일치하지 않습니다'],
    search: ['검색', '찾기'],
    newsletter: ['뉴스레터', '구독', '소식지'],
    payment: ['신용카드', '카드 번호', '카드 소지자', '만료일', 'cvv'],
    coupon: ['쿠폰 코드', '쿠폰', '할인 코드'],
    captcha: ['캡차', '로봇이 아닙니다', '인증'],
    addressStrong: ['거리', '도시', '우편번호', '국가', '주소'],
    addressWeak: ['주소'],
    phone: ['전화번호', '전화', '휴대전화'],
    nextButton: ['로그인', '계속', '다음', '등록', '계정 만들기', '제출', '비밀번호 저장', '비밀번호 변경'],
  },
};

/** Lowercase, fold accents and Arabic marks, keep letters/digits of every supported script. */
export function normalise(value: string): string {
  return value.toLowerCase()
    .replace(/\u00df/g, 'ss').replace(/\u0131/g, 'i').replace(/\u00e6/g, 'ae').replace(/\u0153/g, 'oe')
    .replace(/\u00f8/g, 'o').replace(/\u0111/g, 'd')
    .normalize('NFD').replace(/[\u0300-\u036f]/g, '')
    .replace(/[\u0640\u064b-\u065f\u0670]/g, '')
    .replace(/[^a-z0-9\u0400-\u04ff\u0600-\u06ff\u0900-\u097f\u3040-\u30ff\u4e00-\u9fff\uac00-\ud7af\u1100-\u11ff]+/g, ' ')
    .trim();
}
export interface TokenSet {
  tokens: ReadonlySet<string>;
  /** Compact (space-free) forms of every entry, for substring matching. */
  phrases: readonly string[];
}

function buildSet(category: LexiconCategory): TokenSet {
  const tokens = new Set<string>();
  const phrases: string[] = [];
  for (const language of Object.keys(LEXICONS) as LexiconLanguage[]) {
    for (const entry of LEXICONS[language][category]) {
      const normalised = normalise(entry);
      if (!normalised) continue;
      // Only single-word entries become tokens; multi-word entries match as
      // compact phrases, so e.g. "wrong password" never makes the bare word
      // "password" an error signal.
      if (!normalised.includes(' ')) tokens.add(normalised);
      phrases.push(normalised.replace(/ /g, ''));
    }
  }
  return { tokens, phrases };
}

const sets = new Map<LexiconCategory, TokenSet>();
export function tokenSet(category: LexiconCategory): TokenSet {
  let set = sets.get(category);
  if (!set) {
    set = buildSet(category);
    sets.set(category, set);
  }
  return set;
}

export interface TextHints {
  compact: string;
  tokens: ReadonlySet<string>;
}

export function hintsOf(parts: readonly string[]): TextHints {
  const spaced = normalise(parts.filter(Boolean).join(' '));
  return { compact: spaced.replace(/ /g, ''), tokens: new Set(spaced.split(' ').filter(Boolean)) };
}

export function hits(hints: TextHints, category: LexiconCategory): boolean {
  const set = tokenSet(category);
  for (const token of hints.tokens) if (set.tokens.has(token)) return true;
  for (const phrase of set.phrases) {
    // Short Latin phrases ("il", "via", "ara") substring-match inside
    // unrelated words of other languages; they only count as whole tokens
    // (handled above). CJK/Arabic/Cyrillic phrases have no word boundaries
    // to tokenise, so substring matching stays for them at any length.
    if (phrase.length >= 4 || /[^\x00-\x7F]/.test(phrase)) {
      if (phrase && hints.compact.includes(phrase)) return true;
    }
  }
  return false;
}

/** True when the text contains an error phrase in any supported language. */
export function containsErrorText(text: string): boolean {
  if (!text.trim()) return false;
  return hits(hintsOf([text]), 'errors');
}
