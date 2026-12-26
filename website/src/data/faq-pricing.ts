// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// The /pricing/ FAQ: what is free, which version is current, and what happens
// to IISpeed and 1.x licenses. Rendered visibly and as FAQPage
// JSON-LD from the same source. Technical questions live in the docs.

import type { FaqEntry } from './faq-shared';
import { COMMERCIAL_EMAIL, LICENSE_CLAUSE } from './product-facts.mjs';
import { VERSION_MAP } from './version-map.mjs';

const CURRENT = VERSION_MAP[0];

const link = (href: string, text: string) =>
  `<a href="${href}" class="text-interactive hover:text-interactive-hover underline">${text}</a>`;

export const faqPricing: FaqEntry[] = [
  {
    q: 'Is the software really free?',
    a: `Yes. mod_pagespeed is ${LICENSE_CLAUSE}: free to install and run, in development and in production, on any number of servers. The rule packs we publish are free too, and the same for everyone: the edge-SEO pack is available now (${link('/packs/', 'rule packs')}), and the packs we have planned will be free when they ship.`,
  },
  {
    q: 'Which version is current?',
    a: `mod_pagespeed ${CURRENT.release}, released ${CURRENT.date}. From 2.5.0 on, the packages, the container images, the NuGet package and the IIS installer all carry the release number; the Helm chart keeps its own chart version (${CURRENT.helmChart}). ${link('/docs/release-notes/#version-map', 'The version map')} lists every release.`,
  },
  {
    q: 'Will it break my site?',
    a: 'Transforms are deliberately conservative, and the design falls back to your original content when an optimization step fails. Test on staging, then disable any path, URL pattern or transform type with one line of config.',
  },
  {
    q: 'What if We-Amp disappears?',
    a: `Your deployment keeps running. The software is ${LICENSE_CLAUSE} and there is no kill switch in the request path, so the code stays yours to build, patch and fork.`,
  },
  {
    q: 'I have an IISpeed or mod_pagespeed 1.x subscription or license. What now?',
    a: `Your subscription or license moves to mod_pagespeed at no cost, and you keep the paid term you have left. A license without a paid term left does not include support. An existing IISpeed subscription can also be renewed until 1 December 2027. If your paid term runs past that date, it still includes help by email, but we promise no critical fixes after 1 December 2027. Existing customers keep their current rate when they renew their IISpeed subscription. While it runs, it includes ${link('/docs/migrate-from-iispeed/#help-with-the-move', 'help by email')} with the move and with mod_pagespeed. Request the transfer through the ${link('/contact/?topic=iispeed-transfer', 'license-transfer form')}; other questions go to ${link(`mailto:${COMMERCIAL_EMAIL}`, COMMERCIAL_EMAIL)}.`,
  },
];
