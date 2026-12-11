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
# A developer tool, run by hand and never by the app: refreshes the list of
# browsers that Android trusts to say which website asks for a passkey
# (the format CallingAppInfo.getOrigin expects). The app ships the file as it
# is in the repository and downloads nothing. Review the diff before you
# commit it: every entry lets that browser speak for any website.
set -euo pipefail
cd "$(dirname "$0")/.."
out=app/src/main/assets/privileged_browsers.json
url=https://www.gstatic.com/gpm-passkeys-privileged-apps/apps.json
tmp=$(mktemp)
curl --fail --silent --show-error --location "$url" -o "$tmp"
python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); assert isinstance(d.get("apps"), list) and d["apps"]; print(len(d["apps"]), "browsers")' "$tmp"
mv "$tmp" "$out"
git --no-pager diff --stat -- "$out" || true
