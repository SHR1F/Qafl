// Shared behaviour for the site fixtures in e2e/sites/real. Each page is
// built from the structure of a public sign-in page (field names, steps,
// buttons), never from its code or artwork. Accounts and passwords here
// are fake and exist only in the e2e vault (e2e/fake-host/vault.json).
(function () {
  const PASSWORDS = {};
  function accounts(site) {
    const phone = site === 'vodafone';
    const a = phone ? '01001234567' : `alice.${site}@qafl.test`;
    const b = phone ? '01009876543' : `bob.${site}@qafl.test`;
    PASSWORDS[a] = `e2e-${site}-alice`;
    PASSWORDS[b] = `e2e-${site}-bob`;
    return [a, b];
  }
  function normal(value) {
    return String(value || '').trim().toLowerCase().replace(/\s+/g, '');
  }
  function check(account, password) {
    return PASSWORDS[normal(account)] !== undefined && PASSWORDS[normal(account)] === password;
  }
  function state(values) {
    let el = document.getElementById('state');
    if (!el) {
      el = document.createElement('pre');
      el.id = 'state';
      el.style.cssText = 'position:fixed;bottom:0;left:0;font:11px monospace;opacity:.6;margin:0';
      document.body.append(el);
    }
    const current = JSON.parse(el.textContent || '{}');
    el.textContent = JSON.stringify(Object.assign(current, values));
  }
  function signedIn(site, account) {
    state({ signedIn: normal(account) });
    const target = `/real/welcome.html?site=${encodeURIComponent(site)}&account=${encodeURIComponent(normal(account))}`;
    if (window.opener && window.name === 'qafl-popup') {
      window.opener.postMessage({ type: 'fixture-signed-in', account: normal(account) }, '*');
      window.close();
      return;
    }
    setTimeout(() => { location.href = target; }, 50);
  }
  function wrong(element) {
    state({ failures: String(Number(JSON.parse(document.getElementById('state')?.textContent || '{}').failures || 0) + 1) });
    if (element) { element.hidden = false; element.style.display = ''; }
  }
  function submits() {
    const value = Number(JSON.parse(document.getElementById('state')?.textContent || '{}').submits || 0) + 1;
    state({ submits: String(value) });
  }
  window.QaflFixture = { accounts, check, state, signedIn, wrong, submits, normal };
  document.addEventListener('DOMContentLoaded', () => state({}));
})();
