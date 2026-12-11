#!/usr/bin/env bash
#
#  Copyright (C) 2026 Qafl contributors
#
#  This program is free software: you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation, either version 2 or (at your option)
#  version 3 of the License.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program.  If not, see <http://www.gnu.org/licenses/>.
#
# MOBILE.md section 10, compatibility: a vault edited by the phone's code
# opens in KeePassXC with every change. Values are compared, never printed.
set -euo pipefail
cd "$(dirname "$0")/.."
out="${1:-$(mktemp -d)}"
mkdir -p "$out"
vault="$out/edited.kdbx"
pass="qafl-core"
cargo run --quiet --locked --example edit_compat -- ../../tests/data/qafl-core/rust-written.kdbx "$pass" "$vault"

# show ENTRY [options...] / list
show() { local entry="$1"; shift; printf '%s\n' "$pass" | keepassxc-cli show -q "$@" "$vault" "$entry" 2>/dev/null; }
list() { printf '%s\n' "$pass" | keepassxc-cli ls -q -R -f "$vault" 2>/dev/null; }
check() {
  local what="$1" expected="$2" actual="$3"
  if [ "$actual" = "$expected" ]; then
    echo "ok   $what"
  else
    echo "FAIL $what"
    fail=1
  fi
}
fail=0
check "edited password" "edited-on-the-phone-2026" "$(show "Banking/حساب البنك" -s -a Password)"
check "one-time code saved as otp" "yes" "$(show "Banking/حساب البنك" -s -a otp | grep -q '^otpauth://totp/' && echo yes || echo no)"
check "favorite tag" "yes" "$(show "Banking/حساب البنك" -a Tags | grep -qi favorite && echo yes || echo no)"
check "new card number" "4111111111111111" "$(show "Banking/Phone card" -s -a "Card number")"
check "new card type" "card" "$(show "Banking/Phone card" -a "Qafl type")"
check "Arabic notes" "بطاقة للسفر" "$(show "Banking/Phone card" -a Notes)"
check "app link" "androidapp://com.example.mail" "$(show "Banking/Email" -a KP2A_URL)"
check "duplicate" "yes" "$(list | grep -q "Email (copy)" && echo yes || echo no)"
check "deleted item in the recycle bin" "yes" "$(list | grep -q "Recycle Bin/Root Entry" && echo yes || echo no)"
check "scanned code" "yes" "$(show "Scanned Shop" -s -a otp | grep -q '^otpauth://totp/.*digits=8' && echo yes || echo no)"
check "passkey relying party" "example.com" "$(show "Example passkey" -a KPEX_PASSKEY_RELYING_PARTY)"
check "passkey user handle" "dXNlci0x" "$(show "Example passkey" -s -a KPEX_PASSKEY_USER_HANDLE)"
check "passkey tag" "yes" "$(show "Example passkey" -a Tags | grep -q Passkey && echo yes || echo no)"
# The private key is a P-256 PKCS#8 key that OpenSSL reads (KeePassXC
# reads it with Botan). Only the key type is printed, never the key.
check "passkey private key" "yes" "$(show "Example passkey" -s -a KPEX_PASSKEY_PRIVATE_KEY_PEM | openssl pkey -noout -text 2>/dev/null | grep -q 'NIST CURVE: P-256' && echo yes || echo no)"
exit "$fail"
