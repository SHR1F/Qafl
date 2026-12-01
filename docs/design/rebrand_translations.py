"""Check the Batch 11 migration and apply Batch DK wording to the English Qt catalog.

Run from any directory: python docs/design/rebrand_translations.py [--check]
Only source and translation text of matching messages changes. XML formatting,
line endings, plural forms, unfinished status and obsolete entries stay intact.

The brand is "Qafl" in every <source> and in every language's <translation>, except
Arabic (keepassxc_ar.ts) where it is written in Arabic script inside <translation>.
Batch DK leaves the source keys intact and only writes keepassxc_en_US.ts.
The reviewer applies dk-arabic-strings.tsv separately.
"""

import argparse
from pathlib import Path
import re
import xml.etree.ElementTree as XML
from xml.sax.saxutils import escape


CATALOGS = Path(__file__).resolve().parents[2] / "share" / "translations"
CONTEXTS = {
    b"ApplicationSettingsWidget",
    b"ApplicationSettingsWidgetGeneral",
    b"DatabaseOpenDialog",
    b"DatabaseOpenWidget",
    b"DatabaseSettingsWidgetBrowser",
    b"DatabaseWidget",
    b"GlobalShortcutsPortal",
    b"KeyFileEditWidget",
    b"MainWindow",
    b"NewDatabaseWizard",
    b"PasskeyExportDialog",
    b"PasskeyImportDialog",
    b"PasswordEditWidget",
    b"ReportsWidgetHibp",
    b"WelcomeWidget",
}
EXCEPTIONS = {b"KeePassXC database file selected"}
EXACT = {
    b"AboutDialog": {b"About KeePassXC"},
    b"QObject": {
        b"KeePassXC - cross-platform password manager",
        b"Another instance of KeePassXC is already running.",
        b"KeePassXC is not running. No open database to lock",
        b"KeePassXC - Error",
    },
}
ARABIC_BRAND = "قفل".encode("utf-8")
ARABIC_CATALOG = "keepassxc_ar.ts"
BRAND = re.compile(rb"\bKeePassXC\b(?!-Browser)")
# Either the legacy or the migrated brand; used to recognise a message on repeated runs.
ANY_BRAND = re.compile(rb"\b(?:KeePassXC|Qafl)\b(?!-Browser)")
CONTEXT = re.compile(rb"<context>\s*<name>([^<]+)</name>.*?</context>", re.S)
MESSAGE = re.compile(rb"<message\b[^>]*>.*?</message>", re.S)
TEXT = re.compile(rb"(<(?:source|translation)\b[^>]*>)(.*?)(</(?:source|translation)>)", re.S)
TRANSLATION = re.compile(rb"<translation(?:\s[^>]*)?(?:/>|>.*?</translation>)", re.S)
ENGLISH_CATALOG = "keepassxc_en_US.ts"

DK_APP_CONTEXTS = {
    "AccessControlDialog",
    "AutoType",
    "AutoTypeSelectDialog",
    "BrowserAccessControlDialog",
    "BrowserEntrySaveDialog",
    "BrowserPasskeysConfirmationDialog",
    "BrowserService",
    "BrowserSettingsWidget",
    "EditGroupWidgetKeeShare",
    "PickcharsDialog",
}
DK_QOBJECT_KEYS = {
    "KeePassXC association failed, try again",
    "Failed to init KeePassXC crypto.",
    "WARNING: You are using an old key file format which KeePassXC may\n"
    "stop supporting in the future.\n\nPlease consider generating a new key file.",
}
DK_HELP = {
    "&Donate": "Support KeePassXC (upstream)",
    "&Getting Started": "&Getting Started (KeePassXC)",
    "&User Guide": "&User Guide (KeePassXC)",
    "&Keyboard Shortcuts": "&Keyboard Shortcuts (KeePassXC)",
    "&Online Help": "KeePassXC documentation (upstream)",
}


def apply_dk(catalog):
    count = 0

    def context(match):
        name = match[1].decode("utf-8")
        if name not in DK_APP_CONTEXTS | {"MainWindow", "QObject"}:
            return match[0]

        def message(node):
            nonlocal count
            raw = node[0]
            parsed = XML.fromstring(raw)
            translation = parsed.find("translation")
            if translation is None or translation.get("type") in {"vanished", "obsolete"}:
                return raw
            source = parsed.findtext("source", "")
            if name == "MainWindow":
                wording = DK_HELP.get(source, source)
            elif name in DK_APP_CONTEXTS or source in DK_QOBJECT_KEYS:
                wording = BRAND.sub(b"Qafl", source.encode("utf-8")).decode("utf-8")
            else:
                wording = source
            if wording == source or wording == translation.text:
                return raw
            count += 1
            encoded = escape(wording, {'"': "&quot;", "'": "&apos;"}).encode("utf-8")
            return TRANSLATION.sub(lambda _: b"<translation>" + encoded + b"</translation>", raw, count=1)

        return MESSAGE.sub(message, match[0])

    return CONTEXT.sub(context, catalog), count


def migrate(catalog, arabic=False):
    count = 0

    def context(match):
        name = match[1]

        def message(node):
            nonlocal count
            raw = node[0]
            source = re.search(rb"<source>(.*?)</source>", raw, re.S)
            if not source or re.search(rb'<translation\s+[^>]*type="(?:vanished|obsolete)"', raw):
                return raw
            key = source[1]
            legacy = ANY_BRAND.sub(b"KeePassXC", key)  # compare against the legacy wording on repeated runs
            selected = legacy in EXACT.get(name, ()) or (name in CONTEXTS and legacy not in EXCEPTIONS)
            if not selected and arabic and re.search(rb"Qafl", key):
                # Strings that were written for Qafl (never KeePassXC): only the translation's brand changes.
                count += 1
                return TEXT.sub(
                    lambda f: f[1] + (re.sub(rb"Qafl", ARABIC_BRAND, f[2]) if f[1].startswith(b"<translation") else f[2]) + f[3],
                    raw,
                )
            if not selected or not ANY_BRAND.search(key):
                return raw
            count += 1

            def field(match):
                if arabic and match[1].startswith(b"<translation"):
                    return match[1] + ANY_BRAND.sub(ARABIC_BRAND, match[2]) + match[3]
                return match[1] + BRAND.sub(b"Qafl", match[2]) + match[3]

            return TEXT.sub(field, raw)

        return MESSAGE.sub(message, match[0])

    return CONTEXT.sub(context, catalog), count


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--check", action="store_true", help="check Batch 11 keys and Batch DK English wording")
    args = parser.parse_args()
    catalogs = sorted(CATALOGS.glob("*.ts")) if args.check else [CATALOGS / ENGLISH_CATALOG]
    matched = 0
    updated = 0
    for catalog in catalogs:
        original = catalog.read_bytes()
        revised, count = migrate(original, catalog.name == ARABIC_CATALOG)
        if catalog.name == ENGLISH_CATALOG:
            revised, dk_count = apply_dk(revised)
            count += dk_count
        XML.fromstring(revised)
        if revised != original:
            updated += 1
            matched += count
            if not args.check:
                catalog.write_bytes(revised)
    print(f"{matched} matching messages in {updated} of {len(catalogs)} catalogs")
    return int(args.check and updated != 0)


if __name__ == "__main__":
    raise SystemExit(main())
