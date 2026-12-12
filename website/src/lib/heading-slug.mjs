// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * The id a section heading gets from its text when the page gives none
 * (src/components/SectionHeading.astro): lower case, letters, digits and
 * hyphens. "Fix it at the server" -> "fix-it-at-the-server".
 * @param {string} text plain text or rendered HTML (tags are dropped)
 * @returns {string}
 */
export function headingSlug(text) {
  return text
    .replace(/<[^>]*>/g, ' ')
    .replace(/&[a-z0-9#]+;/gi, ' ')
    .toLowerCase()
    .replace(/[^a-z0-9\s_-]/g, '')
    .trim()
    .replace(/[\s_]+/g, '-')
    .replace(/-+/g, '-')
    .replace(/^-|-$/g, '');
}
