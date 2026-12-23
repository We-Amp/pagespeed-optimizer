// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The Shiki theme for every code sample: ink on white. Comments take the
// secondary text colour, keywords and tag names are semibold; no hue carries
// meaning, and every token clears 4.5:1 on white and on the pale yellow band.

const INK = '#17140c';
const SECONDARY = '#55524a';

/** @type {import('shiki').ThemeRegistrationRaw} */
export const codeTheme = {
  name: 'mod-pagespeed-ink',
  type: 'light',
  colors: { 'editor.background': '#ffffff', 'editor.foreground': INK },
  settings: [
    {
      scope: ['comment', 'punctuation.definition.comment'],
      settings: { foreground: SECONDARY },
    },
    {
      scope: [
        'keyword',
        'storage',
        'entity.name.tag',
        'markup.heading',
        'support.type.property-name',
      ],
      settings: { foreground: INK, fontStyle: 'bold' },
    },
  ],
};
