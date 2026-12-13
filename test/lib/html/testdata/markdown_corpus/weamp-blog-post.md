---
title: Why we serve Markdown to crawlers | PageSpeed Optimizer blog
description: Agents read text, not layout. A short note on what goes into the Markdown copy and what stays out.
date: 2026-09-14T08:00:00Z
---

# Why we serve Markdown to crawlers

By the optimizer team ·

An AI agent that fetches a product page spends most of its token budget on markup it throws away. A Markdown copy carries the same words in a fraction of the bytes.

![Bar chart comparing HTML and Markdown sizes](/blog/img/bytes-chart.png)Median page size before and after conversion.

## What stays in

Headings, paragraphs, lists, tables and code keep their structure, so a reader can still cite a section.

> The copy should read like the page, minus the furniture.

## What goes out

Navigation, footers, cookie notices and anything the visitor cannot see.

## Related posts

- [Notes from our AVIF rollout](/blog/avif/)
- [Inside the variant cache](/blog/cache/)

Get new posts by email.

Sign me up
