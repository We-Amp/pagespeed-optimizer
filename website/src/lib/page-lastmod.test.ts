// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

import { execFileSync } from 'node:child_process';
import { mkdirSync, mkdtempSync, readFileSync, rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { afterAll, beforeAll, describe, expect, it, vi } from 'vitest';
import {
  IGNORE_REVS_FILE,
  clampPublished,
  examplePublishedDates,
  inheritSkippedDates,
  knownPublished,
  latestDate,
  parseIgnoreRevs,
  parseLog,
  pageFileForRoute,
  readIgnoreRevs,
  recordFirstDates,
  routeFamilyLastmods,
  routeForPageFile,
  staticPageDates,
  staticPageLastmods,
} from './page-lastmod.mjs';

describe('routeForPageFile', () => {
  it('maps static .astro pages to their trailing-slash URL', () => {
    expect(routeForPageFile('index.astro')).toBe('/');
    expect(routeForPageFile('pricing.astro')).toBe('/pricing/');
    expect(routeForPageFile('alternatives/index.astro')).toBe('/alternatives/');
    expect(routeForPageFile('download/apt-yum.astro')).toBe('/download/apt-yum/');
  });

  it('skips dynamic routes and endpoints', () => {
    expect(routeForPageFile('examples/[slug].astro')).toBeNull();
    expect(routeForPageFile('docs/[slug].md.ts')).toBeNull();
    expect(routeForPageFile('api/product.json.ts')).toBeNull();
  });
});

describe('latestDate', () => {
  it('picks the newest known date and ignores unknowns', () => {
    expect(latestDate(['2026-01-02', null, '2026-03-04'])).toBe('2026-03-04');
    expect(latestDate([null, null])).toBeNull();
  });
});

// A throwaway repository with two commits on fixed dates, plus a full and a
// depth-1 clone of it: the depth-1 clone is what a default CI checkout looks like.
const root = mkdtempSync(join(tmpdir(), 'page-lastmod-'));
const origin = join(root, 'origin');
const full = join(root, 'full');
const shallow = join(root, 'shallow');

function git(cwd: string, args: string[], date?: string) {
  execFileSync('git', args, {
    cwd,
    stdio: 'ignore',
    env: {
      ...process.env,
      GIT_AUTHOR_NAME: 'test',
      GIT_AUTHOR_EMAIL: 'test@example.invalid',
      GIT_COMMITTER_NAME: 'test',
      GIT_COMMITTER_EMAIL: 'test@example.invalid',
      ...(date && { GIT_AUTHOR_DATE: date, GIT_COMMITTER_DATE: date }),
    },
  });
}

function write(base: string, rel: string) {
  mkdirSync(join(base, rel, '..'), { recursive: true });
  writeFileSync(join(base, rel), rel);
}

beforeAll(() => {
  mkdirSync(origin);
  git(origin, ['init', '-q']);
  write(origin, 'src/pages/pricing.astro');
  write(origin, 'src/pages/index.astro');
  write(origin, 'src/pages/examples/[slug].astro');
  write(origin, 'src/pages/guide/index.astro');
  write(origin, 'src/pages/vs/thing.astro');
  write(origin, 'src/pages/old-name.astro');
  git(origin, ['add', '.']);
  git(origin, ['commit', '-q', '-m', 'one'], '2025-03-01T12:00:00Z');
  write(origin, 'src/components/home/Hero.astro');
  write(origin, 'src/data/examples-data.json');
  git(origin, ['add', '.']);
  git(origin, ['commit', '-q', '-m', 'two'], '2025-06-15T12:00:00Z');
  writeFileSync(join(origin, 'src/pages/guide/index.astro'), 'revised');
  git(origin, ['commit', '-q', '-am', 'three'], '2025-09-01T12:00:00Z');
  // A markup-only change, marked with the trailer: it dates nothing.
  writeFileSync(join(origin, 'src/pages/guide/index.astro'), 'markup only');
  git(origin, ['commit', '-q', '-am', 'four', '-m', 'Lastmod: skip'], '2025-10-01T12:00:00Z');
  // A rename marked with the trailer, and a plain rename.
  mkdirSync(join(origin, 'src/pages/alternatives'), { recursive: true });
  git(origin, ['mv', 'src/pages/vs/thing.astro', 'src/pages/alternatives/thing.astro']);
  git(origin, ['commit', '-q', '-m', 'five', '-m', 'Lastmod: skip'], '2025-11-01T12:00:00Z');
  git(origin, ['mv', 'src/pages/old-name.astro', 'src/pages/new-name.astro']);
  git(origin, ['commit', '-q', '-m', 'six'], '2025-12-01T12:00:00Z');
  git(root, ['clone', '-q', `file://${origin}`, full]);
  git(root, ['clone', '-q', '--depth', '1', `file://${origin}`, shallow]);
});

afterAll(() => rmSync(root, { recursive: true, force: true }));

// git-date caches whether history is usable once per process, so each clone
// gets a fresh copy of the module.
async function freshGitLastModified() {
  vi.resetModules();
  return (await import('./git-date')).gitLastModified;
}

async function freshGitDates() {
  vi.resetModules();
  const mod = await import('./git-date');
  return { last: mod.gitLastModified, first: mod.gitFirstCommitted };
}

describe('sitemap dates for .astro pages', () => {
  it('dates each page from its last commit, home from its sections too', async () => {
    const dateOf = await freshGitLastModified();
    const map = staticPageLastmods(full, dateOf);
    expect(map.get('/pricing/')).toBe('2025-03-01T00:00:00.000Z');
    expect(map.get('/')).toBe('2025-06-15T00:00:00.000Z');
    expect(map.has('/examples/[slug]/')).toBe(false);
    expect(routeFamilyLastmods(full, dateOf)).toContainEqual({
      prefix: '/examples/',
      iso: '2025-06-15T00:00:00.000Z',
    });
  });

  it('omits the date in a shallow clone instead of using the checkout date', async () => {
    const dateOf = await freshGitLastModified();
    expect(staticPageLastmods(shallow, dateOf).size).toBe(0);
    expect(routeFamilyLastmods(shallow, dateOf)).toEqual([]);
  });

  it('omits the date for a page with no history', () => {
    const map = staticPageLastmods(full, () => null);
    expect(map.size).toBe(0);
  });
});

describe('article dates for .astro pages', () => {
  it('maps a route back to its page file', () => {
    expect(pageFileForRoute(full, '/pricing/')).toBe(join(full, 'src/pages/pricing.astro'));
    expect(pageFileForRoute(full, '/guide/')).toBe(join(full, 'src/pages/guide/index.astro'));
    expect(pageFileForRoute(full, '/')).toBe(join(full, 'src/pages/index.astro'));
    expect(pageFileForRoute(full, '/missing/')).toBeNull();
  });

  it('skips a Lastmod: skip commit for the modified date', async () => {
    const { last } = await freshGitDates();
    expect(last(join(full, 'src/pages/guide/index.astro'))).toBe('2025-09-01');
  });

  it('follows renames, through a skipped rename too', async () => {
    const { last, first } = await freshGitDates();
    expect(staticPageDates(full, '/alternatives/thing/', last, first)).toEqual({
      published: '2025-03-01',
      modified: '2025-03-01',
    });
    expect(staticPageDates(full, '/new-name/', last, first)).toEqual({
      published: '2025-03-01',
      modified: '2025-12-01',
    });
  });

  it('has no publication date on or before the import', async () => {
    const { last, first } = await freshGitDates();
    expect(staticPageDates(full, '/guide/', last, first, '2025-03-01')).toEqual({
      published: null,
      modified: '2025-09-01',
    });
    expect(staticPageDates(full, '/guide/', last, first, '2025-02-28').published).toBe(
      '2025-03-01',
    );
  });

  it('publishes at the first commit and modifies at the last', async () => {
    const { last, first } = await freshGitDates();
    expect(staticPageDates(full, '/guide/', last, first)).toEqual({
      published: '2025-03-01',
      modified: '2025-09-01',
    });
    expect(staticPageDates(full, '/missing/', last, first)).toEqual({
      published: null,
      modified: null,
    });
  });

  it('has no dates in a shallow clone', async () => {
    const { last, first } = await freshGitDates();
    expect(staticPageDates(shallow, '/guide/', last, first)).toEqual({
      published: null,
      modified: null,
    });
  });

  it('never publishes after the last modification', () => {
    expect(clampPublished('2025-05-01', '2025-04-01')).toBe('2025-04-01');
    expect(clampPublished('2025-03-01', '2025-04-01')).toBe('2025-03-01');
    expect(clampPublished(null, '2025-04-01')).toBeNull();
  });

  it('dates each record from the oldest version that has it', () => {
    const history = [
      { date: '2025-09-01', text: 'a,b,c' },
      { date: '2025-06-01', text: 'a,b' },
      { date: '2025-03-01', text: 'a' },
    ];
    const records = (text: string) => new Map(text.split(',').map((k) => [k, k]));
    expect(recordFirstDates(history, records)).toEqual(
      new Map([
        ['a', '2025-03-01'],
        ['b', '2025-06-01'],
        ['c', '2025-09-01'],
      ]),
    );
  });
});

describe('Lastmod: skip and the import cut-off', () => {
  const log =
    'a\x1f2025-09-01\x1ffix markup\n\nLastmod: skip\n\x1e\n' +
    'b\x1f2025-06-01\x1fnew copy\n\x1e\n' +
    'c\x1f2025-03-01\x1fadd\n\x1e';

  it('reads the trailer from the log', () => {
    expect(parseLog(log).map((e) => [e.sha, e.date, e.skip])).toEqual([
      ['a', '2025-09-01', true],
      ['b', '2025-06-01', false],
      ['c', '2025-03-01', false],
    ]);
  });

  it('dates a skipped version as the version before it', () => {
    expect(inheritSkippedDates(parseLog(log)).map((e) => e.date)).toEqual([
      '2025-06-01',
      '2025-06-01',
      '2025-03-01',
    ]);
  });

  it('treats a first commit on or before the import as unknown', () => {
    expect(knownPublished('2025-03-01', '2025-03-01')).toBeNull();
    expect(knownPublished('2025-02-01', '2025-03-01')).toBeNull();
    expect(knownPublished('2025-04-01', '2025-03-01')).toBe('2025-04-01');
    expect(knownPublished('2025-04-01', null)).toBe('2025-04-01');
    expect(knownPublished(null, null)).toBeNull();
  });

  it('dates examples added after the import only', () => {
    const entry = (slug: string) => `  {\n    slug: '${slug}',\n  },`;
    const history = [
      { date: '2025-09-01', text: [entry('old'), entry('new')].join('\n') },
      { date: '2025-03-01', text: entry('old') },
    ];
    expect(examplePublishedDates('/site', () => history, '2025-03-01')).toEqual(
      new Map([['new', '2025-09-01']]),
    );
  });
});

describe('.lastmod-ignore-revs', () => {
  const A = 'a'.repeat(40);
  const B = 'B'.repeat(40);

  it('reads full SHAs, skipping blank lines and comments', () => {
    expect(parseIgnoreRevs(`# header\n\n${A} # one\n${B}\n`)).toEqual(
      new Set([A, B.toLowerCase()]),
    );
  });

  it('refuses an abbreviated or malformed SHA', () => {
    expect(() => parseIgnoreRevs('8462b79e7\n')).toThrow(/not a full commit SHA/);
  });

  it('treats a listed commit as Lastmod: skip', () => {
    const log = `${A}\x1f2025-09-01\x1flayout\n\x1e\n${'c'.repeat(40)}\x1f2025-03-01\x1fadd\n\x1e`;
    expect(parseLog(log, new Set([A])).map((e) => e.skip)).toEqual([true, false]);
    expect(parseLog(log).map((e) => e.skip)).toEqual([false, false]);
  });

  it('lists only full SHAs in the site file', () => {
    const text = readFileSync(join(__dirname, '..', '..', IGNORE_REVS_FILE), 'utf8');
    expect(parseIgnoreRevs(text).size).toBeGreaterThan(0);
  });

  describe('in a repository', () => {
    const repo = mkdtempSync(join(tmpdir(), 'ignore-revs-'));
    const page = join(repo, 'site/src/pages/pricing.astro');

    beforeAll(() => {
      git(repo, ['init', '-q']);
      write(join(repo, 'site'), 'src/pages/pricing.astro');
      git(repo, ['add', '.']);
      git(repo, ['commit', '-q', '-m', 'add'], '2025-03-01T12:00:00Z');
      writeFileSync(page, 'layout only');
      git(repo, ['commit', '-q', '-am', 'layout'], '2025-09-01T12:00:00Z');
    });

    afterAll(() => rmSync(repo, { recursive: true, force: true }));

    it('dates a page past a listed commit, from the nearest file up to the repository', async () => {
      expect((await freshGitDates()).last(page)).toBe('2025-09-01');
      const head = execFileSync('git', ['rev-parse', 'HEAD'], { cwd: repo, encoding: 'utf8' });
      writeFileSync(join(repo, 'site', IGNORE_REVS_FILE), `${head.trim()}\n`);
      expect(readIgnoreRevs(join(repo, 'site/src/pages'))).toEqual(new Set([head.trim()]));
      expect((await freshGitDates()).last(page)).toBe('2025-03-01');
      expect(readIgnoreRevs(repo).size).toBe(0);
    });
  });
});
