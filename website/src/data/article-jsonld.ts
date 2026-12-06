// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// The TechArticle node for the site's article-shaped `.astro` pages (the
// comparisons under /alternatives/, the explainers). The author and publisher
// are the one Organization by `@id`, the product is the one product node by
// `@id`, and the dates come from git history (src/lib/page-dates.ts).

import { articleDateFields, type PageDates } from '../lib/page-dates';
import { ORGANIZATION_PUBLISHER, ORGANIZATION_REF } from './organization';
import { productRef } from './software-jsonld';

export async function techArticleJsonLd(article: {
  url: string;
  headline: string;
  description: string;
  dates: PageDates;
  image?: string;
  /** What the article is about besides the product (e.g. the compared tool). */
  about?: Record<string, unknown>[];
}) {
  return {
    '@context': 'https://schema.org',
    '@type': 'TechArticle',
    headline: article.headline,
    description: article.description,
    url: article.url,
    mainEntityOfPage: article.url,
    ...(article.image && { image: article.image }),
    author: ORGANIZATION_REF,
    publisher: ORGANIZATION_PUBLISHER,
    ...articleDateFields(article.dates),
    about: [...(article.about ?? []), await productRef()],
  };
}
