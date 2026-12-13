#!/usr/bin/env node
// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// Reads one UTC day of a combined access log on stdin, runs the crawler cost
// meter's own parser and classifier over it (src/lib/crawler-cost/), and
// prints that day's aggregates as one JSON object: counts per crawler name and
// totals only. Nothing from the log is written anywhere; no network use.
//
//   zcat access.log.1.gz | node scripts/crawler-cost-daily.mjs --date 2026-12-06
//
// Exit 1 with a reason on stderr when the input is not one day of a combined
// log (see dailyRow in src/lib/crawler-cost/daily.ts).
import { Readable } from 'node:stream';
import { fileURLToPath } from 'node:url';
import { build } from 'esbuild';

const root = fileURLToPath(new URL('..', import.meta.url));

function usage(msg) {
  if (msg) process.stderr.write(`crawler-cost-daily: ${msg}\n`);
  process.stderr.write('usage: crawler-cost-daily.mjs --date YYYY-MM-DD < access.log\n');
  process.exit(2);
}

const args = process.argv.slice(2);
const at = args.indexOf('--date');
if (at < 0 || !args[at + 1]) usage('--date is required');
const date = args[at + 1];

// The meter is TypeScript with JSON imports, written for the browser bundle.
// Bundle it for Node in memory and import it from a data: URL.
const bundled = await build({
  stdin: {
    contents:
      "export { analyzeFiles } from './src/lib/crawler-cost/analyze';\n" +
      "export { dailyRow } from './src/lib/crawler-cost/daily';\n",
    resolveDir: root,
    loader: 'ts',
  },
  bundle: true,
  platform: 'node',
  format: 'esm',
  write: false,
  logLevel: 'silent',
});
const { analyzeFiles, dailyRow } = await import(
  `data:text/javascript;base64,${Buffer.from(bundled.outputFiles[0].text).toString('base64')}`
);

const source = {
  name: 'stdin',
  size: 0,
  stream: () => Readable.toWeb(process.stdin),
};

try {
  const agg = await analyzeFiles([source]);
  process.stdout.write(`${JSON.stringify(dailyRow(agg, date))}\n`);
} catch (e) {
  process.stderr.write(`crawler-cost-daily: ${e instanceof Error ? e.message : String(e)}\n`);
  process.exit(1);
}
