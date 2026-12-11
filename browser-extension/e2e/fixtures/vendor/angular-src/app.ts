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

import '@angular/compiler';
import { Component, enableProdMode, provideZonelessChangeDetection, signal } from '@angular/core';
enableProdMode();
import { FormsModule, ReactiveFormsModule, FormControl, FormGroup } from '@angular/forms';
import { bootstrapApplication } from '@angular/platform-browser';

export interface MountOptions {
  template: string;
  /** Field names; each becomes a template-driven model property and a reactive FormControl. */
  fields: string[];
  updateOn?: 'change' | 'blur' | 'submit';
}

export function mount(selector: string, options: MountOptions) {
  const Root = Component({
    selector,
    standalone: true,
    imports: [FormsModule, ReactiveFormsModule],
    template: options.template,
  })(class {
    model: Record<string, string> = Object.fromEntries(options.fields.map(field => [field, '']));
    form = new FormGroup(Object.fromEntries(options.fields.map(field =>
      [field, new FormControl('', { nonNullable: true, updateOn: options.updateOn ?? 'change' })])));
    submitted = signal('');
    submit() {
      this.submitted.set(JSON.stringify({ model: this.model, form: this.form.getRawValue() }));
    }
    get state() {
      return JSON.stringify({ model: this.model, form: this.form.getRawValue() });
    }
    /** One flat record per field: the ngModel value, else the reactive control's. */
    get flat() {
      const form = this.form.getRawValue() as Record<string, string>;
      return JSON.stringify(Object.fromEntries(options.fields.map(field => [field, this.model[field] || form[field] || ''])));
    }
  });
  return bootstrapApplication(Root as never, { providers: [provideZonelessChangeDetection()] });
}
