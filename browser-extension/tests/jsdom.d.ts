// Minimal typing for the jsdom package (no @types/jsdom dependency allowed).
declare module 'jsdom' {
  export class JSDOM {
    constructor(html?: string, options?: { url?: string });
    window: Window;
  }
}
