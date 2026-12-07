<div dir="rtl" align="center">

<img src="design/qafl-logo/qafl-app.svg" alt="قفل" width="76" height="76" />

# قفل · Qafl

**مدير كلمات مرور هادئ وحديث بمعرفة صفرية لنظام ويندوز — مبني على محرك KDBX 4 من KeePassXC، ومصمّم أصلًا للعربية (من اليمين لليسار) والإنجليزية.**

[![الرخصة: GPL v2/v3](https://img.shields.io/badge/License-GPL--2.0%20%2F%20GPL--3.0-097B60.svg)](../COPYING)
[![تنسيق الخزنة: KDBX 4](https://img.shields.io/badge/Vault-KDBX%204%20(Argon2id%20%2B%20AES--256%20%2F%20ChaCha20)-1D4ED8.svg)](../DESIGN.md)
[![مبني بـ Qt 6 و C++20](https://img.shields.io/badge/Built%20with-Qt%206%20%2F%20C%2B%2B20-41CD52.svg)](../INSTALL.md)
[![دعم عربي RTL كامل](https://img.shields.io/badge/RTL-العربية%20100%25%20%2B%20English-B45309.svg)](../README.md)

[الموقع الرسمي](https://shr1f.github.io/Qafl/) · [الإصدارات](https://github.com/SHR1F/Qafl/releases) · [سياسة الخصوصية](https://shr1f.github.io/Qafl/privacy.html) · [النسخة الإنجليزية](../README.md) · [الإبلاغ عن مشكلة](https://github.com/SHR1F/Qafl/issues)

</div>

<div dir="rtl">

> [!NOTE]
> **قفل (Qafl)** مشروع مفتوح المصدر مستقل مبني على [KeePassXC](https://keepassxc.org/)، وليس تابعًا أو معتمدًا من فريق KeePassXC. تبقى ملفات خزنتك بصيغة `.kdbx` متوافقة 100% مع KeePassXC وKeePassDX (أندرويد) وStrongbox (آيفون). النسخ التجريبية الحالية لويندوز غير موقّعة رقميًا؛ يُفضَّل الاحتفاظ بنسخة احتياطية قبل تجربتها.

---

## لقطات من الواجهة

![واجهة قفل الرئيسية بالعربية من اليمين لليسار](screenshots/main-arabic-warm-light.png)

| الصفحة الرئيسية · العربية | الإعدادات · العربية RTL |
| :---: | :---: |
| ![الصفحة الرئيسية في قفل بالعربية](screenshots/home-ar.png) | ![الإعدادات في قفل بالعربية](screenshots/settings-general-ar.png) |

| المظهر الداكن · Night Dark | 111 شعار موقع مدمج دون اتصال |
| :---: | :---: |
| ![واجهة قفل بالمظهر الداكن](screenshots/main-night-dark.png) | ![معرض الشعارات المدمجة في قفل](screenshots/brand-gallery-dark.png) |

---

## أبرز المميزات

- **فتح فوري للخزنة بلا تجميد:** فك تشفير Argon2id يعمل في خيط خلفي منفصل عن الواجهة، مع تخزين مؤقت للخلفية الهندسية وحركات سلسة بمعدل 60 إطارًا في الثانية تحترم إعداد تقليل الحركة في النظام.
- **تجربة عربي RTL أصلية 100%:** ترجمة عربية كاملة ومُدقَّقة آليًا (`scripts/i18n_audit.py`)، عكس كامل للأيقونات الاتجاهية، إعدادات متوازنة ومفاتيح تبديل على الحافة النهائية، وعزل تلقائي للنصوص اللاتينية (كلمات المرور والروابط ورموز 2FA)، مع خطوط IBM Plex Sans Arabic وIBM Plex Mono المدمجة.
- **تخصيص كامل وإمكانية وصول عالية:** تكبير فوري للواجهة (`85%–150%` عبر `Ctrl++` / `Ctrl+-` / `Ctrl+0`)، وضعان للكثافة (`مريح` و`مضغوط`)، 4 ألوان تمييز متوافقة مع معيار WCAG AA، مظهر فاتح وداكن ومظهر تباين عالٍ AAA، و10 أقسام إعدادات تُطبَّق فورًا مع بحث مباشر.
- **111 شعارًا مدمجًا بالألوان الكاملة دون إنترنت:** يتعرف قفل على أشهر المواقع محليًا دون أي اتصال بالشبكة، مع أيقونات حرفية أنيقة للعناصر الخاصة.
- **مركز المتصفح ومفاتيح المرور + ماسح QR للمصادقة الثنائية دون اتصال:** تكامل مباشر مع إضافة KeePassXC-Browser عبر قناة محلية مشفّرة، إدارة مفاتيح المرور (Passkeys)، وماسح رموز QR فوري يعمل بالكامل دون إنترنت (`ZXing`) مع اكتشاف تلقائي لرموز `otpauth://` من الشاشة أو الحافظة أو صورة ومحو فوري لذاكرة الصورة.
- **مزامنة سحابية بمعرفة صفرية ونسخ احتياطي متتابع:**
  - **ثلاثة أوضاع للتخزين:** التبديل في أي وقت بين **الجهاز فقط**، **السحابة + الجهاز (موصى به)**، و**السحابة فقط** (تخزين مؤقت مشفّر يُمحى تلقائيًا عند القفل).
  - **4 طرق مزامنة:** مجلدات المزامنة التلقائية بنقرة واحدة (مجلدات OneDrive وDropbox وGoogle Drive وiCloud وSyncthing على جهازك)، وربط مباشر مع Google Drive وDropbox عبر OAuth 2.0 + PKCE مع حفظ الرموز مشفّرة عبر Windows DPAPI، وخوادم WebDAV / Nextcloud الذاتية.
  - **دمج آمن ضد التعارض ونسخ احتياطية متتابعة:** حفظ ذرّي محلي أولًا، وسجل نسخ احتياطية في `.qafl-backups/` مع استعادة غير متلفة كنسخة منفصلة.

---

## الأمان والخصوصية

- **بنية معرفة صفرية بالكامل:** لا توجد خوادم لقفل، ولا حسابات مستخدمين، ولا تتبّع أو تحليلات. كلمات المرور الرئيسية ومفاتيحك وبياناتك لا تغادر جهازك أبدًا.
- **تشفير قياسي موثوق:** تنسيق KDBX 4 (`AES-256` أو `ChaCha20` مع `Argon2id` و`HMAC-SHA-256`) عبر مكتبة Botan 3.
- **حماية رموز السحابة:** تُشفَّر رموز OAuth وكلمات مرور WebDAV باستخدام Windows DPAPI ولا تُكتب أبدًا في `qafl.ini` أو ملفات السجلات.
- راجع [سياسة الخصوصية الكاملة](https://shr1f.github.io/Qafl/privacy.html) وملف [الإبلاغ الأمني](../SECURITY.md).

---

## البناء من المصدر (Windows · MSYS2 UCRT64)

```bash
pacman -S --needed \
  mingw-w64-ucrt-x86_64-toolchain \
  mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-qt6-base \
  mingw-w64-ucrt-x86_64-qt6-svg \
  mingw-w64-ucrt-x86_64-qt6-tools \
  mingw-w64-ucrt-x86_64-botan \
  mingw-w64-ucrt-x86_64-libgcrypt \
  mingw-w64-ucrt-x86_64-minizip \
  mingw-w64-ucrt-x86_64-qrencode \
  mingw-w64-ucrt-x86_64-zxing-cpp \
  mingw-w64-ucrt-x86_64-zlib

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_TESTS=ON -DWITH_GUI_TESTS=ON -DKPXC_FEATURE_DOCS=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
python scripts/i18n_audit.py --check-qm build
```

---

## المساهمة والإبلاغ عن المشكلات

- يمكنك الإبلاغ عن المشكلات أو اقتراح الميزات بالعربية أو الإنجليزية عبر [صفحة المشكلات (Issues)](https://github.com/SHR1F/Qafl/issues).
- يُرجى تضمين إصدار ويندوز ورقم البناء والخطوات باستخدام خزنة تجريبية فقط، وعدم مشاركة كلمات مرور حقيقية أو ملفات خزنة أبدًا.

---

## الحقوق والرخصة

يعتمد قفل على مشروع [KeePassXC](https://keepassxc.org/) مفتوح المصدر، مع كل الشكر لفريق KeePassXC وجميع المساهمين فيه. البرنامج مرخّص بموجب رخصة GNU GPL الإصدار 2 أو 3؛ راجع ملف [`COPYING`](../COPYING) للتفاصيل.

</div>
