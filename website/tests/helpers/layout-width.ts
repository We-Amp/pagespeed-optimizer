// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import type { Page } from '@playwright/test';

// The width a page is laid out in: the window without the room that
// scrollbar-gutter (global.css) keeps for a scrollbar, which differs per
// platform. clientWidth leaves that room in when the scrollbar is hidden.
export const layoutWidth = (page: Page) =>
  page.evaluate(() => document.documentElement.getBoundingClientRect().width);
