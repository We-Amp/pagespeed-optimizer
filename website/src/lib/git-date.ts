// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

/**
 * Build-time "last updated" dates from git history.
 *
 * `gitLastModified(file)` returns the committer date (YYYY-MM-DD) of the last
 * commit that touched `file`, or null when git cannot answer honestly: no git
 * binary, the file is not inside a work tree (an exported tarball), or the
 * clone is shallow (a depth-1 checkout reports the HEAD date for every file,
 * which would be a wrong answer presented as a right one). Callers fall back
 * to the frontmatter `lastUpdated` in that case.
 *
 * A commit whose message has a `Lastmod: skip` line dates nothing: every
 * reader here skips it (its changes count as made by the commit before it),
 * so a markup-only change does not re-date pages or their sitemap entries.
 * A commit listed in `.lastmod-ignore-revs` counts the same way.
 * A first-commit date on or before the site's import into this repository is
 * not a publication date (`SITE_IMPORT_COMMIT` in page-lastmod.mjs).
 *
 * Server-side only: this runs inside `astro build` / `astro dev`, never in the
 * browser. Results are cached per file for the lifetime of the process.
 */
import { execFileSync } from 'node:child_process';
import { existsSync } from 'node:fs';
import { dirname, resolve } from 'node:path';
import {
  LOG_FORMAT,
  SITE_IMPORT_COMMIT,
  firstCountedDate,
  inheritSkippedDates,
  knownPublished,
  lastCountedDate,
  parseLog as parseLogWith,
  readIgnoreRevs,
} from './page-lastmod.mjs';

const dateCache = new Map<string, string | null>();
let historyUsable: boolean | null = null;

const GIT_TIMEOUT_MS = 10_000;

const ignoreRevsCache = new Map<string, Set<string>>();

/**
 * `parseLog` with the ignore-revs list that applies to `cwd`
 * (`.lastmod-ignore-revs`, see page-lastmod.mjs): a listed commit counts as
 * `Lastmod: skip`.
 */
function parseLog(out: string, cwd: string) {
  let revs = ignoreRevsCache.get(cwd);
  if (!revs) {
    revs = readIgnoreRevs(cwd);
    ignoreRevsCache.set(cwd, revs);
  }
  return parseLogWith(out, revs);
}

function git(args: string[], cwd: string): string {
  try {
    return execFileSync('git', args, {
      cwd,
      encoding: 'utf8',
      stdio: ['ignore', 'pipe', 'ignore'],
      timeout: GIT_TIMEOUT_MS,
      // Room for a whole data file's content (`gitFileHistory`).
      maxBuffer: 64 * 1024 * 1024,
    }).trim();
  } catch (err) {
    const e = err as { code?: string; signal?: string };
    if (e.code === 'ETIMEDOUT' || e.signal === 'SIGTERM') {
      console.warn(`git-date: git ${args[0]} timed out after ${GIT_TIMEOUT_MS} ms in ${cwd}`);
    }
    throw err;
  }
}

function canUseHistory(cwd: string): boolean {
  if (historyUsable !== null) return historyUsable;
  try {
    historyUsable =
      git(['rev-parse', '--is-inside-work-tree'], cwd) === 'true' &&
      git(['rev-parse', '--is-shallow-repository'], cwd) !== 'true';
  } catch {
    historyUsable = false;
  }
  return historyUsable;
}

const importDateCache = new Map<string, string | null>();

/**
 * The committer date of `SITE_IMPORT_COMMIT` in the repository holding `cwd`,
 * or null when that commit is not in its history (another repository, a test
 * fixture) or history is unusable.
 */
export function gitImportDate(cwd: string = process.cwd()): string | null {
  const cached = importDateCache.get(cwd);
  if (cached !== undefined) return cached;
  let date: string | null = null;
  if (canUseHistory(cwd)) {
    try {
      const out = git(['show', '-s', '--format=%cs', `${SITE_IMPORT_COMMIT}^{commit}`], cwd);
      if (/^\d{4}-\d{2}-\d{2}$/.test(out)) date = out;
    } catch {
      date = null;
    }
  }
  importDateCache.set(cwd, date);
  return date;
}

/**
 * @param filePath Path to a tracked file, absolute or relative to the
 *   process working directory (the site root during a build).
 * @returns The date of the last commit that touched it and counts (not
 *   `Lastmod: skip`) as YYYY-MM-DD, or null when unavailable. Renames are
 *   followed, so a skipped rename falls back to the commit before it.
 */
export function gitLastModified(filePath: string): string | null {
  const abs = resolve(process.cwd(), filePath);
  const cached = dateCache.get(abs);
  if (cached !== undefined) return cached;

  let date: string | null = null;
  if (existsSync(abs) && canUseHistory(dirname(abs))) {
    try {
      date = lastCountedDate(
        parseLog(git(['log', '--follow', LOG_FORMAT, '--', abs], dirname(abs)), dirname(abs)),
      );
    } catch {
      date = null;
    }
  }
  dateCache.set(abs, date);
  return date;
}

const firstCache = new Map<string, string | null>();

/**
 * The committer date (YYYY-MM-DD) of the commit that first added `filePath`,
 * following renames and skipping `Lastmod: skip` commits, as a publication
 * date: null when it is on or before the site's import (`knownPublished`), or
 * under the same conditions as `gitLastModified` (no git, not a work tree, a
 * shallow clone: a depth-1 checkout would report the HEAD date as the date
 * every file was added). The trailer is read from the full log rather than
 * filtered with --invert-grep, so a skipped rename does not cut --follow off.
 *
 * @param filePath Path to a tracked file, absolute or relative to the
 *   process working directory.
 */
export function gitFirstCommitted(filePath: string): string | null {
  const abs = resolve(process.cwd(), filePath);
  const cached = firstCache.get(abs);
  if (cached !== undefined) return cached;

  let date: string | null = null;
  if (existsSync(abs) && canUseHistory(dirname(abs))) {
    try {
      const log = parseLog(
        git(['log', '--follow', LOG_FORMAT, '--', abs], dirname(abs)),
        dirname(abs),
      );
      date = knownPublished(firstCountedDate(log), gitImportDate(dirname(abs)));
    } catch {
      date = null;
    }
  }
  firstCache.set(abs, date);
  return date;
}

/**
 * Every committed version of `filePath`, newest first, as `{ date, text }`
 * (committer date YYYY-MM-DD and the file's content at that commit). Null
 * under the same conditions as `gitLastModified` (no git, not a work tree, a
 * shallow clone), or when git fails. Renames are not followed. A
 * `Lastmod: skip` commit's version carries the date of the commit before it.
 *
 * @param filePath Path to a tracked file, absolute or relative to the
 *   process working directory.
 */
export function gitFileHistory(filePath: string): Array<{ date: string; text: string }> | null {
  const abs = resolve(process.cwd(), filePath);
  const cwd = dirname(abs);
  if (!existsSync(abs) || !canUseHistory(cwd)) return null;
  try {
    const rel = git(['ls-files', '--full-name', '--', abs], cwd);
    if (!rel) return null;
    const log = inheritSkippedDates(parseLog(git(['log', LOG_FORMAT, '--', abs], cwd), cwd));
    return log.map(({ sha, date }) => ({ date, text: git(['show', `${sha}:${rel}`], cwd) }));
  } catch {
    return null;
  }
}
