// Fake background for the in-page preview iframes (see inpage-preview.html).
// Injected into the preview copies of menu.html / prompt.html only; the real
// extension pages get chrome.* from the browser. Fixture data matches
// inpage-preview.ts. Set sessionStorage 'qafl-preview-state' = 'locked'
// before opening the menu to preview the locked state.
(function () {
  var pageUrl = 'https://example.com/login';
  var entries = [
    {
      uuid: 'u-alice', title: 'Example', username: 'alice@example.com', url: pageUrl,
      group: 'Browser', database: 'Personal', hasTotp: true, hasPasskey: false,
      favorite: true, expired: false,
    },
    {
      uuid: 'u-bob', title: 'Example Forum', username: 'bob', url: 'https://forum.example.com/',
      group: 'Browser', database: 'Personal', hasTotp: false, hasPasskey: false,
      favorite: false, expired: false,
    },
  ];
  function isLocked() {
    try { return sessionStorage.getItem('qafl-preview-state') === 'locked'; } catch { return false; }
  }
  function reply(value) { return { ok: true, value: value }; }
  window.chrome = {
    runtime: {
      id: 'preview',
      getURL: function (path) { return new URL(path, location.href).href; },
      sendMessage: function (message) {
        switch (message.type) {
          case 'getSession':
            return Promise.resolve(reply({
              connection: isLocked() ? { kind: 'locked' } : { kind: 'unlocked', databases: ['Personal'] },
              protocol: 2, compatibility: 'ok',
            }));
          case 'unlock':
            try { sessionStorage.removeItem('qafl-preview-state'); } catch {}
            return Promise.resolve(reply({
              connection: { kind: 'unlocked', databases: ['Personal'] }, protocol: 2, compatibility: 'ok',
            }));
          case 'siteLogins': return Promise.resolve(reply(entries));
          case 'secrets':
            return Promise.resolve(reply({ uuid: message.uuid, totp: '482 913', totpPeriod: 30, totpRemaining: 17, password: 'old-password-1' }));
          case 'generate': return Promise.resolve(reply({ password: 'x7#Kq9mZ2w!vR4$', strengthBits: 72 }));
          case 'groups':
            return Promise.resolve(reply([
              { name: 'Personal', uuid: 'root-uuid', path: '' },
              { name: 'Browser', uuid: 'browser-uuid', path: 'Browser' },
              { name: 'Work', uuid: 'work-uuid', path: 'Work' },
            ]));
          default:
            return Promise.resolve(reply(message.type === 'saveLogin' ? { saved: true } : {}));
        }
      },
    },
    action: { openPopup: function () { return Promise.resolve(); } },
  };
})();
