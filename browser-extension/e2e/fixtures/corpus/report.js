// Mirrors what the page's own listeners saw into #state, so a test can tell
// a value that only sits in the DOM from one the page received through its
// input events. Fields are matched by selector, including inside open
// shadow roots (events are read from composedPath). Test only.
window.qaflReport = function (fields) {
  const state = Object.fromEntries(Object.keys(fields).map(key => [key, '']));
  let out = document.getElementById('state');
  if (!out) {
    out = document.createElement('pre');
    out.id = 'state';
    document.body.append(out);
  }
  const write = () => { out.textContent = JSON.stringify(state); };
  const seen = event => {
    const target = event.composedPath()[0];
    if (!(target instanceof HTMLInputElement)) return;
    for (const [key, selector] of Object.entries(fields)) {
      if (target.matches(selector)) state[key] = target.value;
    }
    write();
  };
  document.addEventListener('input', seen, true);
  document.addEventListener('change', seen, true);
  write();
};
