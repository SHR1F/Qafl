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

import { request } from '../shared/contract';
import { formatCode } from './kit';

export interface CodeState {
  /** Undefined until the first answer. */
  code?: string;
  remaining: number;
  period: number;
  /** The code changed since the last call (not true for the first one). */
  fresh: boolean;
}

/** Follows one item's one-time code while it is on show. Returns what stops it. */
export function watchCode(uuid: string, onChange: (state: CodeState) => void): () => void {
  let stopped = false;
  let code: string | undefined;
  let remaining = 0;
  let period = 30;

  const ask = () => {
    void request('secrets', { uuid, fields: ['totp'] })
      .then(secrets => {
        if (stopped || secrets.totp === undefined) return;
        const next = formatCode(secrets.totp);
        const fresh = code !== undefined && code !== next;
        code = next;
        period = secrets.totpPeriod && secrets.totpPeriod > 0 ? secrets.totpPeriod : period;
        remaining = secrets.totpRemaining ?? period;
        onChange({ code, remaining, period, fresh });
      })
      .catch(() => {
        if (stopped) return;
        remaining = period;
        onChange({ code, remaining, period, fresh: false });
      });
  };
  ask();
  const timer = setInterval(() => {
    if (remaining > 0) remaining -= 1;
    if (remaining <= 0) ask();
    else onChange({ code, remaining, period, fresh: false });
  }, 1000);
  return () => {
    stopped = true;
    clearInterval(timer);
  };
}
