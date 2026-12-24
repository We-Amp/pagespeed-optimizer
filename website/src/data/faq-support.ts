// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// The /support/ page FAQ: how security updates arrive and how the signed
// artifacts are verified. Rendered visibly on the page and emitted as FAQPage JSON-LD from the
// same entries, so the structured data never says more than the page does.
// Answers may contain HTML; JSON-LD callers pipe them through stripHtml().

import type { FaqEntry } from './faq-shared';

const link = (href: string, text: string) =>
  `<a href="${href}" class="text-interactive hover:text-interactive-hover underline">${text}</a>`;

export const faqSupport: FaqEntry[] = [
  {
    q: 'How do security updates reach me?',
    a: `Everyone gets security fixes at the same time. Security fixes ship as regular releases through the channel you installed from, and the ${link('/docs/release-notes/', 'release notes')} list them under Security. Every release from 2.6.0 on carries its SPDX SBOM and VEX document, and both are also in the source tree.`,
  },
  {
    q: 'What is signed today?',
    a: `The apt and yum repositories are GPG-signed with the repository signing key. From 2.5.0 on, each mod_pagespeed GitHub release carries one signature, SHA256SUMS.asc, made with a separate release signing key over the SHA256SUMS file that lists every release file; the release files carry no per-file .asc signatures. The Windows installer is Authenticode-signed by We-Amp B.V. The optimizer worker has its own GitHub releases: from 2.5.1 on they carry SHA256SUMS.asc too, made with the same release signing key, and from 2.13.0 on every package also has its own Sigstore signature, in a .sigstore.json file beside it. The container images are cosign-signed and carry an SBOM attestation and build provenance. Every release from 2.6.0 on carries its SPDX SBOM and VEX document, and both are also in the source tree. See ${link('#hardened-builds', 'signed packages and images')}.`,
  },
  {
    q: 'Can I verify the packages myself?',
    a: `Yes. The apt and yum repositories are GPG-signed, every release asset is listed in SHA256SUMS, the mod_pagespeed releases sign that file from 2.5.0 on, and the SPDX SBOM and OpenVEX file are published in the source tree. The ${link('#verify', 'recipe')} on this page checks both keys, the signature and the checksums.`,
  },
];
