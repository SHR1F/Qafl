// The few Node built-ins the tests read source files with (vitest runs in Node).
declare module 'node:fs' {
  export function readFileSync(path: string | URL, encoding: 'utf8'): string;
}
