#!/usr/bin/env python3
# Copyright (C) 2026 Qafl contributors
#
# This program is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# This program is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with this program.  If not, see <http://www.gnu.org/licenses/>.

"""Writes the fill corpus pages (NN-*.html and frames/*.html) into a folder.

Each page reproduces the structure of a common sign-in page: its field
names, labels, wrappers and flow, reduced to the form. Inputs are owned by
React, Vue or Angular where the original page does that. Each page ends
with a JSON manifest (script#qafl-fixture) that e2e/corpus.spec.ts reads:
the flow, the field to click the Qafl icon on, the fields to check and the
keys the page reports in #state.

Usage, from this folder:  python3 -I generate.py .
Rerunning overwrites the pages; edit this script, not the pages.
"""
import json, html, os, sys
OUT = sys.argv[1]
fixtures = []

def esc(s): return html.escape(str(s), quote=True)

def attrs_html(d):
    return ''.join(f' {k}' if v is True else f' {k}="{esc(v)}"' for k, v in d.items() if v is not None and v is not False)

def sel(f):
    if f.get('id'): return '#' + f['id']
    if f.get('name'): return f'input[name="{f["name"]}"]'
    return f'[data-testid="{f["testid"]}"]'

def field_attrs(f):
    a = {'type': f.get('type'), 'id': f.get('id'), 'name': f.get('name'), 'autocomplete': f.get('ac'),
         'placeholder': f.get('ph'), 'class': f.get('cls'), 'maxlength': f.get('maxlength'),
         'aria-label': f.get('aria'), 'data-testid': f.get('testid'), 'inputmode': f.get('inputmode'),
         'required': f.get('required'), 'spellcheck': f.get('spellcheck'), 'autocapitalize': f.get('autocap'),
         'dir': f.get('dir')}
    a.update(f.get('attrs', {}))
    return a

def vanilla_field(f, binding=''):
    lab = f.get('label')
    mode = f.get('mode', 'label')
    inp = f'<input{attrs_html(field_attrs(f))}{binding}>'
    if f.get('eye'):
        inp = f'<div class="field">{inp}<button type="button" class="eye" aria-label="{esc(f.get("eye_label","Show password"))}"></button></div>'
    if mode == 'label' and lab:
        return f'<label for="{esc(f.get("id",""))}">{esc(lab)}</label>\n    {inp}'
    if mode == 'wrap' and lab:
        return f'<label>{esc(lab)}\n      {inp}</label>'
    if mode == 'float' and lab:
        return f'<div class="float">{inp}<label for="{esc(f.get("id",""))}">{esc(lab)}</label></div>'
    if mode == 'text' and lab:
        return f'<div class="row-label">{esc(lab)}</div>\n    {inp}'
    if mode == 'after' and lab:
        return f'<div class="form-floating">{inp}<label>{esc(lab)}</label></div>'
    return inp

def page(name, title, body, manifest, lang='en', dir_='ltr', head=''):
    manifest = dict(manifest)
    manifest.setdefault('title', title)
    doc = f'''<!doctype html>
<html lang="{lang}" dir="{dir_}">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{esc(title)}</title>
<link rel="stylesheet" href="corpus.css">
{head}</head>
<body>
{body}
<script type="application/json" id="qafl-fixture">{json.dumps(manifest, ensure_ascii=False)}</script>
</body>
</html>
'''
    path = os.path.join(OUT, name + '.html')
    with open(path, 'w', encoding='utf-8') as fh: fh.write(doc)
    fixtures.append(name)

EXTRAS = {
  'remember': '<div class="row"><input type="checkbox" id="remember" name="remember" checked><label for="remember" style="margin:0">{t}</label></div>',
  'forgot': '<p><a class="link" href="#forgot">{t}</a></p>',
  'social': '<div class="social"><button type="button">{t} Google</button><button type="button">{t} Apple</button></div>',
  'tokens': '<input type="hidden" name="authenticity_token" value="tok-1234"><input type="hidden" name="return_to" value="/">',
  'search': '<div role="search"><input type="search" name="q" placeholder="{t}" aria-label="{t}"></div>',
  'newsletter': '<aside><label for="nl">{t}</label><input type="email" id="nl" name="newsletter" autocomplete="email"><button type="button">OK</button></aside>',
}
def extras_html(extras):
    return '\n    '.join(EXTRAS[k].format(t=esc(v)) for k, v in extras)

def report_script(state):
    return f'<script src="report.js"></script>\n<script>qaflReport({json.dumps(state)});</script>'

# ---------- vanilla login ----------
def vanilla_login(name, title, user, pw, *, lang='en', dir_='ltr', heading='Sign in', submit='Sign in',
                  wrapper='form', form_attrs=None, extras=(), pre_extras=(), modal=False, note='',
                  pw_key='password', flow='login'):
    fa = {'id': 'login', 'method': 'post', 'action': '/submit-login', 'novalidate': True}
    fa.update(form_attrs or {})
    fields = [user, pw] if user else [pw]
    inner = '\n    '.join([extras_html(pre_extras)] + [vanilla_field(f) for f in fields] + [extras_html(extras)])
    if wrapper == 'form':
        block = f'<form{attrs_html(fa)}>\n    {inner}\n    <button type="submit">{esc(submit)}</button>\n  </form>'
    else:
        block = f'<div class="login-box" role="presentation">\n    {inner}\n    <div class="button" role="button" tabindex="0" id="submit">{esc(submit)}</div>\n  </div>'
    body = f'<main>\n  <h1>{esc(heading)}</h1>\n  {block}\n</main>'
    state = {}
    if user: state['username'] = sel(user)
    state[pw_key] = sel(pw)
    if modal:
        body = f'''<main><h1>{esc(title)}</h1><button type="button" id="open-login">{esc(heading)}</button></main>
<dialog id="login-dialog"><div class="card">
  <h1>{esc(heading)}</h1>
  {block}
</div></dialog>
<script>document.getElementById('open-login').addEventListener('click', () => document.getElementById('login-dialog').showModal());</script>'''
    body += '\n' + report_script(state)
    manifest = {'framework': 'vanilla', 'flow': flow, 'icon': sel(user or pw),
                'fields': {k: v for k, v in state.items()}, 'state': list(state), 'note': note}
    if modal: manifest['open'] = '#open-login'
    page(name, title, body, manifest, lang, dir_)

# ---------- vanilla identifier first ----------
def vanilla_idfirst(name, title, user, pw, *, lang='en', dir_='ltr', heading='Sign in', next_text='Next',
                    submit='Sign in', mode='toggle', next_kind='button', formless=False, note=''):
    if next_kind == 'button':
        nxt = f'<button type="button" id="next">{esc(next_text)}</button>'
    elif next_kind == 'submit':
        nxt = f'<input type="submit" id="next" value="{esc(next_text)}">'
    else:
        nxt = f'<div class="button" role="button" tabindex="0" id="next">{esc(next_text)}</div>'
    step1 = f'<div id="step-1">\n      {vanilla_field(user)}\n      {nxt}\n    </div>'
    pw_html = vanilla_field(pw)
    if mode == 'toggle':
        step2 = f'<div id="step-2" class="hidden">\n      <p id="who"></p>\n      {pw_html}\n      <button type="submit" id="sign-in">{esc(submit)}</button>\n    </div>'
        script = f'''const user = document.querySelector({json.dumps(sel(user))});
  document.getElementById('next').addEventListener('click', event => {{
    event.preventDefault();
    if (!user.value) return;
    document.getElementById('who').textContent = user.value;
    document.getElementById('step-1').classList.add('hidden');
    document.getElementById('step-2').classList.remove('hidden');
  }});'''
    elif mode == 'keep':
        step2 = f'<div id="step-2" class="hidden">\n      {pw_html}\n      <button type="submit" id="sign-in">{esc(submit)}</button>\n    </div>'
        script = f'''const user = document.querySelector({json.dumps(sel(user))});
  document.getElementById('next').addEventListener('click', event => {{
    event.preventDefault();
    if (!user.value) return;
    document.getElementById('next').classList.add('hidden');
    document.getElementById('step-2').classList.remove('hidden');
  }});'''
    else:  # insert: step 2 is created on demand and step 1 removed
        step2 = '<div id="step-2"></div>'
        script = f'''const user = document.querySelector({json.dumps(sel(user))});
  const step2Html = {json.dumps(pw_html + chr(10) + '<button type="submit" id="sign-in">' + esc(submit) + '</button>')};
  document.getElementById('next').addEventListener('click', event => {{
    event.preventDefault();
    if (!user.value) return;
    const who = document.createElement('p');
    who.id = 'who';
    who.textContent = user.value;
    document.getElementById('step-1').replaceWith(who);
    setTimeout(() => {{ document.getElementById('step-2').innerHTML = step2Html; }}, 150);
  }});'''
    tag = 'div' if formless else 'form'
    fa = '' if formless else ' id="login" method="post" action="/submit-login" novalidate'
    body = f'''<main>
  <h1>{esc(heading)}</h1>
  <{tag}{fa}>
    {step1}
    {step2}
  </{tag}>
</main>
<script>
  {script}
</script>
''' + report_script({'username': sel(user), 'password': sel(pw)})
    manifest = {'framework': 'vanilla', 'flow': 'identifier-first', 'icon': sel(user), 'next': '#next',
                'icon2': sel(pw), 'fields': {'username': sel(user), 'password': sel(pw)},
                'state': ['username', 'password'], 'note': note}
    if mode == 'insert': manifest['fields'] = {'password': sel(pw)}
    page(name, title, body, manifest, lang, dir_)

# ---------- React ----------
REACT_HEAD = '<script src="../vendor/react-18.3.1.min.js"></script>\n<script src="../vendor/react-dom-18.3.1.min.js"></script>\n'
def react_props(f):
    m = {'type': 'type', 'id': 'id', 'name': 'name', 'ac': 'autoComplete', 'ph': 'placeholder', 'cls': 'className',
         'aria': 'aria-label', 'testid': 'data-testid', 'maxlength': 'maxLength', 'inputmode': 'inputMode',
         'spellcheck': 'spellCheck', 'autocap': 'autoCapitalize', 'dir': 'dir'}
    p = {m[k]: v for k, v in f.items() if k in m and v is not None}
    if 'maxLength' in p: p['maxLength'] = int(p['maxLength'])
    for k, v in f.get('attrs', {}).items(): p[k] = v
    return p

def react_field_code(f, key):
    props = json.dumps(react_props(f), ensure_ascii=False)
    inp = f"h('input', Object.assign({props}, {{ value: s.{key}, onChange: e => set('{key}', e.target.value) }}))"
    if f.get('eye'):
        inp = f"h('div', {{ className: 'field' }}, {inp}, h('button', {{ type: 'button', className: 'eye', 'aria-label': {json.dumps(f.get('eye_label','Show password'))} }}))"
    lab = f.get('label'); mode = f.get('mode', 'label')
    if mode == 'label' and lab:
        return f"h('label', {{ htmlFor: {json.dumps(f.get('id'))} }}, {json.dumps(lab, ensure_ascii=False)}), {inp}"
    if mode == 'float' and lab:
        return f"h('div', {{ className: 'float' }}, {inp}, h('label', {{ htmlFor: {json.dumps(f.get('id'))} }}, {json.dumps(lab, ensure_ascii=False)}))"
    if mode == 'text' and lab:
        return f"h('div', {{ className: 'Field' }}, h('span', {{ className: 'Field-label' }}, {json.dumps(lab, ensure_ascii=False)}), {inp})"
    return inp

def react_page(name, title, keys_fields, *, flow, lang='en', dir_='ltr', heading='Sign in', submit='Sign in',
               wrapper='form', step2_keys=(), next_text='Next', note='', modal=False):
    keys = [k for k, _ in keys_fields]
    init = ', '.join(f'{k}: ""' for k in keys)
    step1 = [(k, f) for k, f in keys_fields if k not in step2_keys]
    step2 = [(k, f) for k, f in keys_fields if k in step2_keys]
    s1 = ', '.join(react_field_code(f, k) for k, f in step1)
    s2 = ', '.join(react_field_code(f, k) for k, f in step2)
    if flow == 'identifier-first':
        content = f"""step === 1
        ? h('div', {{ key: 'one' }}, {s1}, h('div', {{ role: 'button', tabIndex: 0, className: 'button', id: 'next', onClick: () => s.{step1[0][0]} && setStep(2) }}, {json.dumps(next_text, ensure_ascii=False)}))
        : h('div', {{ key: 'two' }}, h('p', {{ id: 'who' }}, s.{step1[0][0]}), {s2}, h('button', {{ type: 'submit', id: 'sign-in' }}, {json.dumps(submit, ensure_ascii=False)}))"""
    else:
        content = f"{s1}, h('button', {{ type: 'submit', id: 'sign-in', disabled: !Object.values(s).every(Boolean) }}, {json.dumps(submit, ensure_ascii=False)})"
    outer = f"h('form', {{ onSubmit: e => e.preventDefault(), noValidate: true }}, {content})" if wrapper == 'form' \
        else f"h('div', {{ className: 'login-box' }}, {content})"
    app = f"""<main>
  <h1>{esc(heading)}</h1>
  <div id="root"></div>
  <pre id="state"></pre>
</main>
<script>
  const h = React.createElement;
  function App() {{
    const [s, setState] = React.useState({{ {init} }});
    const [step, setStep] = React.useState(1);
    const set = (key, value) => setState(prev => Object.assign({{}}, prev, {{ [key]: value }}));
    React.useEffect(() => {{ document.getElementById('state').textContent = JSON.stringify(s); }}, [s]);
    return {outer};
  }}
  ReactDOM.createRoot(document.getElementById('root')).render(h(App));
</script>"""
    if modal:
        app = app.replace('<div id="root"></div>', '<button type="button" id="open-login">Log in</button><div id="root" class="hidden"></div>')
        app += "\n<script>document.getElementById('open-login').addEventListener('click', () => document.getElementById('root').classList.remove('hidden'));</script>"
    manifest = {'framework': 'react', 'flow': flow, 'icon': sel(keys_fields[0][1]),
                'fields': {k: sel(f) for k, f in keys_fields}, 'state': keys, 'note': note}
    if flow == 'identifier-first':
        manifest.update({'next': '#next', 'icon2': sel(step2[0][1]), 'fields': {step2[0][0]: sel(step2[0][1])}})
    if modal: manifest['open'] = '#open-login'
    page(name, title, app, manifest, lang, dir_, REACT_HEAD)

# ---------- Vue ----------
VUE_HEAD = '<script src="../vendor/vue-3.5.13.global.prod.js"></script>\n'
def vue_page(name, title, keys_fields, *, flow, lang='en', dir_='ltr', heading='Sign in', submit='Sign in',
             step2_keys=(), next_text='Next', note='', modifiers=None, wrapper='form'):
    modifiers = modifiers or {}
    keys = [k for k, _ in keys_fields]
    def fld(k, f):
        return vanilla_field(f, f' v-model{modifiers.get(k, "")}="s.{k}"')
    step1 = [(k, f) for k, f in keys_fields if k not in step2_keys]
    step2 = [(k, f) for k, f in keys_fields if k in step2_keys]
    if flow == 'identifier-first':
        inner = f'''<template v-if="step === 1">
      {chr(10).join(fld(k, f) for k, f in step1)}
      <button type="button" id="next" @click="s.{step1[0][0]} && (step = 2)">{esc(next_text)}</button>
    </template>
    <template v-else>
      <p id="who">{{{{ s.{step1[0][0]} }}}}</p>
      {chr(10).join(fld(k, f) for k, f in step2)}
      <button type="submit" id="sign-in">{esc(submit)}</button>
    </template>'''
    else:
        inner = '\n    '.join(fld(k, f) for k, f in keys_fields) + f'\n    <button type="submit" id="sign-in">{esc(submit)}</button>'
    tag = 'form @submit.prevent' if wrapper == 'form' else 'div class="login-box"'
    endtag = 'form' if wrapper == 'form' else 'div'
    body = f'''<main id="app">
  <h1>{esc(heading)}</h1>
  <{tag}>
    {inner}
  </{endtag}>
  <pre id="state">{{{{ JSON.stringify(s) }}}}</pre>
</main>
<script>
  Vue.createApp({{ data: () => ({{ step: 1, s: {{ {', '.join(f'{k}: ""' for k in keys)} }} }}) }}).mount('#app');
</script>'''
    manifest = {'framework': 'vue', 'flow': flow, 'icon': sel(keys_fields[0][1]),
                'fields': {k: sel(f) for k, f in keys_fields}, 'state': keys, 'note': note}
    if flow == 'identifier-first':
        manifest.update({'next': '#next', 'icon2': sel(step2[0][1]), 'fields': {step2[0][0]: sel(step2[0][1])}})
    page(name, title, body, manifest, lang, dir_, VUE_HEAD)

# ---------- Angular ----------
ANG_HEAD = '<script src="../vendor/angular-20.3.min.js"></script>\n'
def ang_page(name, title, keys_fields, *, flow, lang='en', dir_='ltr', heading='Sign in', submit='Sign in',
             step2_keys=(), next_text='Next', note='', reactive=(), update_on='change'):
    keys = [k for k, _ in keys_fields]
    def fld(k, f):
        if k in reactive:
            return vanilla_field(f, f' [formControl]="form.controls.{k}"')
        nm = '' if f.get('name') else f' name="{k}"'
        return vanilla_field(f, f'{nm} [(ngModel)]="model.{k}"')
    step1 = [(k, f) for k, f in keys_fields if k not in step2_keys]
    step2 = [(k, f) for k, f in keys_fields if k in step2_keys]
    if flow == 'identifier-first':
        inner = f'''@if (!step2) {{
      {chr(10).join(fld(k, f) for k, f in step1)}
      <button type="button" id="next" (click)="step2 = !!model.{step1[0][0]}">{esc(next_text)}</button>
    }} @else {{
      <p id="who">{{{{ model.{step1[0][0]} }}}}</p>
      {chr(10).join(fld(k, f) for k, f in step2)}
      <button type="submit" id="sign-in">{esc(submit)}</button>
    }}'''
    else:
        inner = '\n    '.join(fld(k, f) for k, f in keys_fields) + f'\n    <button type="submit" id="sign-in">{esc(submit)}</button>'
    template = f'''<form (ngSubmit)="submit()">
    {inner}
  </form>
  <pre id="state">{{{{ flat }}}}</pre>'''
    body = f'''<main>
  <h1>{esc(heading)}</h1>
  <app-login></app-login>
</main>
<script>
  QaflAngular.mount('app-login', {{ fields: {json.dumps(keys)}, updateOn: {json.dumps(update_on)}, template: {json.dumps(template, ensure_ascii=False)} }});
</script>'''
    manifest = {'framework': 'angular', 'flow': flow, 'icon': sel(keys_fields[0][1]),
                'fields': {k: sel(f) for k, f in keys_fields}, 'state': keys, 'note': note}
    if flow == 'identifier-first':
        manifest.update({'next': '#next', 'icon2': sel(step2[0][1]), 'fields': {step2[0][0]: sel(step2[0][1])}})
    page(name, title, body, manifest, lang, dir_, ANG_HEAD)

def U(**kw):  # username-ish field
    kw.setdefault('type', 'text'); return kw
def P(**kw):
    kw.setdefault('type', 'password'); return kw

# =================== the corpus ===================
# 01-10: well-known English sign-in structures, vanilla
vanilla_login('01-code-host-login', 'Code host: username or email + password, hidden tokens',
  U(id='login_field', name='login', ac='username', label='Username or email address', autocap='off'),
  P(id='password', name='password', ac='current-password', label='Password'),
  extras=[('forgot', 'Forgot password?')], pre_extras=[('tokens', '')], form_attrs={'action': '/session'})
vanilla_login('02-social-network-login', 'Social network: email/phone + pass, no autocomplete',
  U(id='email', name='email', type='text', ph='Email address or phone number', mode='none'),
  P(id='pass', name='pass', ph='Password', mode='none'),
  submit='Log in', extras=[('forgot', 'Forgotten password?')])
vanilla_login('03-professional-network', 'Professional network: session_key fields and a Show button in the password',
  U(id='username', name='session_key', type='email', ac='username', label='Email or phone', mode='float'),
  P(id='password', name='session_password', ac='current-password', label='Password', mode='float', eye=True, eye_label='Show'),
  extras=[('remember', 'Keep me logged in')])
vanilla_login('04-webmail-german', 'German webmail: E-Mail-Adresse and Passwort',
  U(id='freemailLoginUsername', name='username', type='email', label='E-Mail-Adresse', ac='email'),
  P(id='freemailLoginPassword', name='password', label='Passwort'),
  lang='de', heading='Anmelden', submit='Login')
vanilla_login('05-portal-portuguese', 'Portuguese portal: E-mail and Senha with placeholders only',
  U(id='login', name='login', type='email', ph='E-mail ou usuário', mode='none'),
  P(id='senha', name='senha', ph='Senha', mode='none'),
  lang='pt-BR', heading='Entrar na sua conta', submit='Entrar')
vanilla_login('06-portal-chinese', 'Chinese portal: phone/username/email placeholder, 密码',
  U(id='TANGRAM__PSP_userName', name='userName', ph='手机号/用户名/邮箱', mode='none', cls='pass-text-input'),
  P(id='TANGRAM__PSP_password', name='password', ph='密码', mode='none', cls='pass-text-input'),
  lang='zh-CN', heading='账号登录', submit='登录')
vanilla_login('07-portal-korean', 'Korean portal: 아이디 and 비밀번호, ids id/pw',
  U(id='id', name='id', ph='아이디', mode='none', maxlength='41', autocap='off'),
  P(id='pw', name='pw', ph='비밀번호', mode='none', maxlength='64'),
  lang='ko', heading='로그인', submit='로그인')
vanilla_login('08-form-without-form', 'Sign-in drawn with divs and no <form> element',
  U(testid='login-email', type='email', aria='Email address', mode='none'),
  P(testid='login-password', aria='Password', mode='none'),
  wrapper='div', submit='Continue')
vanilla_login('09-modal-dialog', 'Login inside a <dialog> opened from a header button',
  U(id='modal-user', name='user', ac='username', label='Username'),
  P(id='modal-pass', name='pass', ac='current-password', label='Password'),
  modal=True, heading='Log in')
vanilla_login('10-search-and-newsletter-around', 'Login with a site search box above and a newsletter box below',
  U(id='user', name='user', ac='username', label='Member ID'),
  P(id='password', name='password', ac='current-password', label='Password'),
  pre_extras=[('search', 'Search the store')], extras=[('newsletter', 'Get our newsletter')],
  note='The search and newsletter boxes must stay empty.')

# 11-18: identifier-first flows, vanilla
vanilla_idfirst('11-identifier-first-hidden-step', 'Identifier first: email, Next, then a password step (no form)',
  U(id='identifierId', name='identifier', type='email', ac='username', label='Email or phone', spellcheck='false'),
  P(id='Passwd', name='Passwd', ac='current-password', label='Enter your password'),
  next_kind='div', formless=True, mode='toggle')
vanilla_idfirst('12-identifier-first-submit-input', 'Identifier first with <input type=submit value=Next>',
  U(id='i0116', name='loginfmt', type='email', ac='username', label='Email, phone, or Skype'),
  P(id='i0118', name='passwd', ac='current-password', label='Password'),
  next_kind='submit', mode='toggle')
vanilla_idfirst('13-identifier-first-continue', 'Store: email Continue, password step inserted later',
  U(id='ap_email', name='email', type='email', ac='username', label='Email or mobile phone number'),
  P(id='ap_password', name='password', ac='current-password', label='Password'),
  next_text='Continue', mode='insert')
vanilla_idfirst('14-identifier-first-keep', 'Payments: email stays, password appears under it',
  U(id='email', name='login_email', type='email', ac='username', label='Email or mobile number'),
  P(id='password', name='login_password', ac='current-password', label='Password'),
  next_text='Next', mode='keep', submit='Log In')
vanilla_idfirst('15-marketplace-continue', 'Marketplace: userid then pass',
  U(id='userid', name='userid', label='Email or username'),
  P(id='pass', name='pass', label='Password'),
  next_text='Continue', mode='toggle')
vanilla_idfirst('16-portal-japanese', 'Japanese portal: ID then password, 次へ',
  U(id='login_handle', name='handle', ph='ID/携帯電話番号/メールアドレス', mode='none'),
  P(id='passwd', name='passwd', ph='パスワード', mode='none'),
  lang='ja', heading='ログイン', next_text='次へ', submit='ログイン', mode='toggle')
vanilla_idfirst('17-mail-portal-username', 'Mail portal: username, Next, password on a new view',
  U(id='login-username', name='username', ac='username', label='Username, email, or mobile'),
  P(id='login-passwd', name='password', ac='current-password', label='Password'),
  mode='insert')
vanilla_idfirst('18-marketplace-spanish', 'Spanish marketplace: Continuar',
  U(id='user_id', name='user_id', type='text', label='E-mail, teléfono o usuario', ac='username'),
  P(id='password', name='password', label='Contraseña', ac='current-password'),
  lang='es', heading='Ingresa tu e-mail, teléfono o usuario', next_text='Continuar', submit='Iniciar sesión', mode='toggle')

# 19-28: React
react_page('19-react-streaming-login', 'React streaming site: userLoginId with floating labels',
  [('username', U(id='id_userLoginId', name='userLoginId', type='email', ac='email', label='Email or mobile number', mode='float')),
   ('password', P(id='id_password', name='password', ac='password', label='Password', mode='float'))], flow='login')
react_page('20-react-music-login', 'React music site: login-username, login-password',
  [('username', U(id='login-username', ph='Email or username', mode='none', ac='username')),
   ('password', P(id='login-password', ph='Password', mode='none', ac='current-password'))], flow='login', submit='Log In')
react_page('21-react-chat-aria', 'React chat app: aria labels, no autocomplete, no ids',
  [('username', U(name='email', aria='Email or Phone Number', mode='none')),
   ('password', P(name='password', aria='Password', mode='none'))], flow='login', submit='Log In', wrapper='div')
react_page('22-react-photo-login', 'React photo app: username label inside, password eye',
  [('username', U(name='username', aria='Phone number, username, or email', mode='none', maxlength='75', autocap='off')),
   ('password', P(name='password', aria='Password', mode='none', eye=True))], flow='login', submit='Log in')
react_page('23-react-microblog-modal', 'React microblog: identifier-first in a modal, then password',
  [('username', U(name='text', ac='username', label='Phone, email, or username', mode='float', id='text-identifier')),
   ('password', P(name='password', ac='current-password', label='Password', mode='float', id='password-step'))],
  flow='identifier-first', step2_keys=('password',), next_text='Next', submit='Log in')
react_page('24-react-dev-tools-login', 'React dev platform: email + password + disabled-until-filled button',
  [('username', U(id='email', name='email', type='email', ac='email', label='Email')),
   ('password', P(id='password', name='password', ac='current-password', label='Password'))], flow='login')
react_page('25-react-workspace-continue', 'React workspace: identifier-first with Continue, username kept above',
  [('username', U(id='username', name='username', type='email', ac='username', label='Email')),
   ('password', P(id='password', name='password', ac='current-password', label='Password'))],
  flow='identifier-first', step2_keys=('password',), next_text='Continue', submit='Log in')
react_page('26-react-travel-modal', 'React travel site: login form revealed by a header button',
  [('username', U(id='email-login', name='user[email]', type='email', ac='username', label='Email')),
   ('password', P(id='password-login', name='user[password]', ac='current-password', label='Password'))],
  flow='login', modal=True, submit='Continue')
react_page('27-react-arabic-rtl', 'React shop, Arabic and RTL',
  [('username', U(id='email', name='email', type='email', ac='username', label='البريد الإلكتروني')),
   ('password', P(id='password', name='password', ac='current-password', label='كلمة المرور', eye=True, eye_label='إظهار كلمة المرور'))],
  flow='login', lang='ar', dir_='rtl', heading='تسجيل الدخول', submit='تسجيل الدخول')
react_page('28-react-turkish', 'React shop, Turkish: E-Posta and Şifre',
  [('username', U(id='login-email', name='login email', type='email', label='E-Posta')),
   ('password', P(id='login-password-input', name='login-password', label='Şifre'))],
  flow='login', lang='tr', heading='Giriş Yap', submit='Giriş yap')

# 29-34: Vue
vue_page('29-vue-video-meetings', 'Vue meetings app: email and password',
  [('username', U(id='email', name='email', type='email', ac='email', label='Email Address')),
   ('password', P(id='password', name='password', ac='current-password', label='Password'))], flow='login')
vue_page('30-vue-marketplace-tabs', 'Vue marketplace: fm-login-id with trimmed v-model',
  [('username', U(id='fm-login-id', name='fm-login-id', ph='Email address or member ID', mode='none')),
   ('password', P(id='fm-login-password', name='fm-login-password', ph='Password', mode='none'))],
  flow='login', modifiers={'username': '.trim'})
vue_page('31-vue-italian-lazy', 'Vue webmail, Italian, v-model.lazy (commits on change only)',
  [('username', U(id='loginEmail', name='loginEmail', type='email', label='Email')),
   ('password', P(id='loginPassword', name='loginPassword', label='Password'))],
  flow='login', lang='it', heading='Accedi', submit='Accedi', modifiers={'username': '.lazy', 'password': '.lazy'})
vue_page('32-vue-storefront-identifier', 'Vue storefront: identifier first',
  [('username', U(id='account_email', name='account[email]', type='email', ac='email', label='Email')),
   ('password', P(id='account_password', name='account[password]', ac='current-password', label='Password'))],
  flow='identifier-first', step2_keys=('password',), next_text='Continue with email', submit='Log in')
vue_page('33-vue-russian-identifier', 'Vue portal, Russian: Логин then Пароль',
  [('username', U(id='passp-field-login', name='login', ac='username', label='Логин или email')),
   ('password', P(id='passp-field-passwd', name='passwd', ac='current-password', label='Пароль'))],
  flow='identifier-first', step2_keys=('password',), lang='ru', heading='Войти', next_text='Войти', submit='Продолжить')
vue_page('34-vue-no-form', 'Vue app without a <form>',
  [('username', U(id='user', ph='Username', mode='none', ac='username')),
   ('password', P(id='pass', ph='Password', mode='none', ac='current-password'))], flow='login', wrapper='div')

# 35-39: Angular
ang_page('35-angular-creative-suite', 'Angular: identifier first, ngModel',
  [('username', U(id='EmailPage-EmailField', type='email', ac='username', label='Email address')),
   ('password', P(id='PasswordPage-PasswordField', ac='current-password', label='Password'))],
  flow='identifier-first', step2_keys=('password',), next_text='Continue')
ang_page('36-angular-telecom-arabic', 'Angular telecom portal, Arabic RTL, reactive forms on blur',
  [('username', U(id='mobile', type='tel', ac='username', label='رقم الموبايل', inputmode='tel')),
   ('password', P(id='password', ac='current-password', label='كلمة السر'))],
  flow='login', lang='ar', dir_='rtl', heading='تسجيل الدخول', submit='دخول', reactive=('username', 'password'), update_on='blur')
ang_page('37-angular-french-identifier', 'Angular portal, French: Continuer',
  [('username', U(id='login', type='email', ac='username', label='Adresse e-mail ou numéro de mobile')),
   ('password', P(id='password', ac='current-password', label='Mot de passe'))],
  flow='identifier-first', step2_keys=('password',), lang='fr', heading="S'identifier", next_text='Continuer', submit='Se connecter')
ang_page('38-angular-material-like', 'Angular with mat-form-field style wrappers and floating labels',
  [('username', U(id='mat-input-0', name='username', ac='username', label='Username', mode='float', cls='mat-mdc-input-element')),
   ('password', P(id='mat-input-1', name='password', ac='current-password', label='Password', mode='float', cls='mat-mdc-input-element'))],
  flow='login')
ang_page('39-angular-bank-like', 'Angular portal with reactive controls (updateOn change)',
  [('username', U(id='userId', ac='username', label='User ID')),
   ('password', P(id='pin', ac='current-password', label='Password'))], flow='login', reactive=('username', 'password'))

# 40: open shadow roots (design-system web components)
page('40-web-components-shadow', 'Web components: inputs inside open shadow roots', '''<main>
  <h1>Log In</h1>
  <form id="login" method="post" action="/submit-login">
    <qafl-text-input field-id="login-username" field-name="username" field-type="text" field-label="Email or username" field-ac="username"></qafl-text-input>
    <qafl-text-input field-id="login-password" field-name="password" field-type="password" field-label="Password" field-ac="current-password"></qafl-text-input>
    <button type="submit">Log In</button>
  </form>
</main>
<script>
  customElements.define('qafl-text-input', class extends HTMLElement {
    connectedCallback() {
      if (this.shadowRoot) return;
      const root = this.attachShadow({ mode: 'open' });
      const id = this.getAttribute('field-id');
      root.innerHTML = '<style>label{display:block;margin:14px 0 6px;font:600 14px system-ui}input{width:100%;height:42px;box-sizing:border-box;padding:0 12px;font-size:16px}</style>'
        + '<label for="' + id + '">' + this.getAttribute('field-label') + '</label>'
        + '<input id="' + id + '" name="' + this.getAttribute('field-name') + '" type="' + this.getAttribute('field-type')
        + '" autocomplete="' + this.getAttribute('field-ac') + '">';
    }
  });
</script>
''' + report_script({'username': '#login-username', 'password': '#login-password'}),
  {'framework': 'web-components', 'flow': 'login', 'icon': '#login-username',
   'fields': {'username': '#login-username', 'password': '#login-password'}, 'state': ['username', 'password']})

# 41: same-origin iframe
page('41-same-origin-iframe', 'Login form inside a same-origin iframe', '''<main>
  <h1>Account</h1>
  <iframe id="login-frame" src="frames/41-inner.html" title="Sign in" style="width:440px;height:360px;border:1px solid #ccc;border-radius:8px"></iframe>
</main>''', {'framework': 'vanilla', 'flow': 'login', 'frame': '#login-frame', 'icon': '#username',
   'fields': {'username': '#username', 'password': '#password'}, 'state': ['username', 'password']})
with open(os.path.join(OUT, 'frames', '41-inner.html'), 'w') as fh:
    fh.write('''<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>Embedded sign-in</title><link rel="stylesheet" href="../corpus.css"></head>
<body style="padding:16px">
<form id="login" method="post" action="/submit-login">
  <label for="username">Username</label><input id="username" name="username" autocomplete="username">
  <label for="password">Password</label><input id="password" name="password" type="password" autocomplete="current-password">
  <button type="submit">Sign in</button>
</form>
<script src="../report.js"></script><script>qaflReport({"username":"#username","password":"#password"});</script>
</body></html>
''')

# 42: cross-origin iframe (identity provider on another site)
page('42-cross-origin-idp-iframe', 'Sign-in widget served by an identity provider in a cross-origin iframe', '''<main>
  <h1>Sign in to the store</h1>
  <iframe id="idp-frame" src="https://idp.qafl-auth.test:{{PORT}}/fixtures/corpus/frames/42-idp.html" title="Sign in" style="width:440px;height:360px;border:1px solid #ccc;border-radius:8px"></iframe>
</main>''', {'framework': 'vanilla', 'flow': 'login', 'frame': '#idp-frame', 'entryHost': 'idp.qafl-auth.test', 'crossOrigin': True, 'icon': '#account_name_text_field',
   'fields': {'username': '#account_name_text_field', 'password': '#password_text_field'}, 'state': ['username', 'password']})
with open(os.path.join(OUT, 'frames', '42-idp.html'), 'w') as fh:
    fh.write('''<!doctype html>
<html lang="en"><head><meta charset="utf-8"><title>Identity provider</title><link rel="stylesheet" href="../corpus.css"></head>
<body style="padding:16px">
<div class="login-box">
  <input id="account_name_text_field" type="text" autocomplete="username webauthn" aria-label="Email or Phone Number" placeholder="Email or Phone Number">
  <input id="password_text_field" type="password" autocomplete="current-password" aria-label="Password" placeholder="Password">
  <div class="button" role="button" tabindex="0" id="sign-in">Sign In</div>
</div>
<script src="../report.js"></script><script>qaflReport({"username":"#account_name_text_field","password":"#password_text_field"});</script>
</body></html>
''')

# 43: React split one-time code with auto-advance
page('43-react-split-otp', 'React: six code boxes with auto-advance', '''<main>
  <h1>Enter the 6-digit code</h1>
  <div id="root"></div>
  <pre id="state"></pre>
</main>
<script>
  const h = React.createElement;
  function App() {
    const [digits, setDigits] = React.useState(['', '', '', '', '', '']);
    const refs = React.useRef([]);
    React.useEffect(() => {
      document.getElementById('state').textContent = JSON.stringify({ otp: digits.join('') });
    }, [digits]);
    const onChange = (index, value) => {
      const digit = value.replace(/\\D/g, '').slice(-1);
      setDigits(prev => prev.map((old, at) => at === index ? digit : old));
      if (digit && refs.current[index + 1]) refs.current[index + 1].focus();
    };
    return h('form', { onSubmit: e => e.preventDefault() },
      h('div', { className: 'otp', role: 'group', 'aria-label': 'Verification code' },
        digits.map((digit, index) => h('input', {
          key: index, ref: element => { refs.current[index] = element; }, className: 'code-box',
          inputMode: 'numeric', maxLength: 1, autoComplete: index === 0 ? 'one-time-code' : 'off',
          'aria-label': 'Digit ' + (index + 1), value: digit, onChange: e => onChange(index, e.target.value),
        }))),
      h('button', { type: 'submit' }, 'Verify'));
  }
  ReactDOM.createRoot(document.getElementById('root')).render(h(App));
</script>''', {'framework': 'react', 'flow': 'otp', 'icon': '.code-box >> nth=0', 'fields': {'otp': '.code-box'}, 'state': ['otp']},
  head=REACT_HEAD)

# 44: Vue split code boxes
page('44-vue-split-otp', 'Vue: six code boxes bound to an array', '''<main id="app">
  <h1>Two-step verification</h1>
  <p>Enter the code from your authenticator app.</p>
  <form @submit.prevent>
    <div class="otp">
      <input v-for="(digit, index) in digits" :key="index" v-model="digits[index]" class="otp-digit"
        :id="'otp-' + index" inputmode="numeric" maxlength="1" :aria-label="'Digit ' + (index + 1)">
    </div>
    <button type="submit">Verify</button>
  </form>
  <pre id="state">{{ JSON.stringify({ otp: digits.join('') }) }}</pre>
</main>
<script>Vue.createApp({ data: () => ({ digits: ['', '', '', '', '', ''] }) }).mount('#app');</script>''',
  {'framework': 'vue', 'flow': 'otp', 'icon': '#otp-0', 'fields': {'otp': '.otp-digit'}, 'state': ['otp']}, head=VUE_HEAD)

# 45: Angular single code field
ang_page('45-angular-one-time-code', 'Angular: one code field with autocomplete one-time-code',
  [('otp', U(id='totp', ac='one-time-code', inputmode='numeric', maxlength='6', label='Authentication code'))],
  flow='otp', heading='Two-factor authentication', submit='Verify')

# 46: plain code field, no autocomplete
vanilla_login('46-verification-code-plain', 'Verification code field labelled only by text',
  None, U(id='verification_code', name='code', label='Verification code', inputmode='numeric', maxlength='6'),
  heading='Check your phone', submit='Verify', pw_key='otp', flow='otp')

# 47: React sign-up with a generated password
react_page('47-react-signup', 'React sign-up: email, new password, confirm',
  [('email', U(id='signup-email', name='email', type='email', ac='email', label='Email')),
   ('new', P(id='new-password', name='password', ac='new-password', label='Create password')),
   ('confirm', P(id='confirm-password', name='confirm', ac='new-password', label='Confirm password'))],
  flow='signup', heading='Create your account', submit='Sign up')

# 48: Vue change password
vue_page('48-vue-change-password', 'Vue settings: change password',
  [('current', P(id='current-password', name='current', ac='current-password', label='Current password')),
   ('new', P(id='new-password', name='new', ac='new-password', label='New password')),
   ('confirm', P(id='confirm-password', name='confirm', ac='new-password', label='Confirm new password'))],
  flow='change-password', heading='Change password', submit='Update password')

# 49: Angular sign-up without autocomplete hints
ang_page('49-angular-signup-plain', 'Angular sign-up without autocomplete hints',
  [('email', U(id='reg-email', type='email', label='Email address')),
   ('new', P(id='reg-password', label='Password')),
   ('confirm', P(id='reg-password2', label='Repeat password'))],
  flow='signup', heading='Register', submit='Register', reactive=('new', 'confirm'))

# 50: SPA navigation to the login view
page('50-spa-navigation', 'Single-page app: the login view is rendered after a client-side navigation', '''<main>
  <nav><a href="#" id="go-login" class="link">Sign in</a></nav>
  <div id="view"><h1>Welcome</h1><p>Browse our catalogue.</p></div>
</main>
<script>
  document.getElementById('go-login').addEventListener('click', event => {
    event.preventDefault();
    history.pushState({}, '', location.pathname + '#/login');
    setTimeout(() => {
      document.getElementById('view').innerHTML = '<h1>Sign in</h1>'
        + '<div class="login-box"><label for="spa-user">Email</label><input id="spa-user" type="email" autocomplete="username">'
        + '<label for="spa-pass">Password</label><input id="spa-pass" type="password" autocomplete="current-password">'
        + '<div class="button" role="button" id="spa-submit">Sign in</div></div>';
    }, 200);
  });
</script>
''' + report_script({'username': '#spa-user', 'password': '#spa-pass'}),
  {'framework': 'vanilla', 'flow': 'login', 'open': '#go-login', 'icon': '#spa-user',
   'fields': {'username': '#spa-user', 'password': '#spa-pass'}, 'state': ['username', 'password']})

# 51: class-only fields (no id or name)
react_page('51-react-class-only', 'React game store: fields identified only by class and test id',
  [('username', U(cls='newlogindialog_TextInput', testid='account-name', label='Sign in with account name', mode='text')),
   ('password', P(cls='newlogindialog_TextInput', testid='account-password', label='Password', mode='text'))], flow='login')

# 52: banking style, autocomplete off everywhere, wrapped labels
vanilla_login('52-bank-autocomplete-off', 'Bank-style: autocomplete=off, labels wrapping the inputs',
  U(id='customer-id', name='customerId', ac='off', label='Customer ID', mode='wrap'),
  P(id='customer-password', name='customerPassword', ac='off', label='Password', mode='wrap'),
  form_attrs={'autocomplete': 'off'}, heading='Online banking', submit='Log on')



# 53-58: patterns the classifier learned (unlinked labels, form-less blocks, phone logins)
page('53-unstyled-router-login', 'Plain admin page with unstyled inputs (21 px tall)', '''<div style="font: 13px sans-serif">
  <p>Administrator login</p>
  <form method="post" action="/submit-login" style="all: revert">
    <table style="all: revert"><tr><td>User Name:</td><td><input style="all: revert" type="text" name="usr" id="usr"></td></tr>
    <tr><td>Password:</td><td><input style="all: revert" type="password" name="pws" id="pws"></td></tr></table>
    <input style="all: revert" type="submit" value="Login">
  </form>
</div>
''' + report_script({'username': '#usr', 'password': '#pws'}),
  {'framework': 'vanilla', 'flow': 'login', 'icon': '#usr', 'fields': {'username': '#usr', 'password': '#pws'},
   'state': ['username', 'password']})
react_page('54-react-unlinked-labels', 'React design system: labels with no for attribute, no names',
  [('username', U(testid='email-input', label='Email', mode='text', attrs={'className': 'Input'})),
   ('password', P(testid='password-input', label='Password', mode='text', attrs={'className': 'Input'}))],
  flow='login', wrapper='div', submit='Sign in')
vanilla_login('55-phone-number-login-ar', 'Egyptian wallet: phone number and password, no autocomplete',
  U(id='msisdn', name='msisdn', type='tel', label='رقم الموبايل', inputmode='tel'),
  P(id='secret', name='secret', label='كلمة السر'),
  lang='ar', dir_='rtl', heading='تسجيل الدخول', submit='دخول')
vanilla_idfirst('56-formless-identifier-next-div', 'Identifier step drawn with divs and a Next div, no form',
  U(testid='identifier', type='email', aria='Email or phone', mode='none'),
  P(testid='secret', aria='Enter your password', mode='none'),
  next_kind='div', formless=True, mode='toggle')
vanilla_login('57-bootstrap-floating', 'Bootstrap floating labels after the inputs, labels without for',
  U(id='floatingInput', name='u', ph=' ', mode='after', label='Username', attrs={'class': 'form-control'}),
  P(id='floatingPassword', name='p', ph=' ', mode='after', label='Password', attrs={'class': 'form-control'}),
  note='Labels follow each input without a for attribute.')
vanilla_login('58-traditional-chinese', 'Traditional Chinese portal: 帳號 and 密碼',
  U(id='acct', name='acct', ph='帳號', mode='none'),
  P(id='pwd', name='pwd', ph='密碼', mode='none'),
  lang='zh-TW', heading='會員登入', submit='登入')

print(len(fixtures), 'pages')
