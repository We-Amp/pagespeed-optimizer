// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// iis-directive-parsers.test.ts — the IIS sources the reference generator
// reads for platform and context data: the directive names
// IisRewriteOptions::ParseAndSetOptions handles itself, and the scope lists
// IisRewriteOptions::GetOptionScope consults.

import { describe, it, expect } from 'vitest';
import { readFileSync } from 'node:fs';
import {
  parseIisHandledDirectives,
  parseIisSingleWords,
  parseStringArray,
} from '../../scripts/lib/reference-parsers.mjs';

const { directives } = JSON.parse(
  readFileSync(new URL('../../src/data/reference/module-directives.json', import.meta.url), 'utf8'),
) as {
  directives: {
    name: string;
    default: string | null;
    defaultNote?: string;
    platforms: string[];
    syntax: Record<string, string | null>;
  }[];
};

// The shape of pagespeed/iis/iis_rewrite_options.cpp, trimmed.
const IIS_SRC = `
const char* const server_only_options[] = {
  "FetcherTimeoutMs",
  "MessageBufferSize",
  "NumRewriteThreads",  // TODO: a comment with "Quoted" text
  "UseNativeFetcher"
};

// Options that can only be used in the main (http) option scope.
const char* const main_only_options[] = {
  "UseNativeFetcher",
  "NativeFetcherMaxKeepaliveRequests"
};

RewriteOptions::OptionSettingResult IisRewriteOptions::ParseAndSetOptions0(
    StringPiece directive, GoogleString* msg, MessageHandler* handler) {
  if (IsDirective(directive, "diagnose")) {
    REDUCE_LOG = false;
  }
  return RewriteOptions::kOptionOk;
}

const char*
IisRewriteOptions::ParseAndSetOptions(
     std::vector<std::string> args, MessageHandler* handler, global_settings& global_config) {
  if (n_args == 2) {
    if (IsDirective(directive, "UsePerVHostStatistics")) {
      result = RewriteOptions::kOptionOk;
    } /* else if (IsDirective(directive, "InstallCrashHandler")) {
    } */ else if (IsDirective(directive, "MessageBufferSize")) {
      result = RewriteOptions::kOptionOk;
    } else if (IsDirective(directive, "NumRewriteThreads") ||
               IsDirective(directive, "NumExpensiveRewriteThreads")) {
      if (IsDirective(arg, "auto")) result = RewriteOptions::kOptionOk;
    }
    // else if (IsDirective(directive, "ForceCaching")) {
  } else if (n_args == 3) {
    if (StringCaseEqual(directive, "CreateSharedMemoryMetadataCache")) {
      result = kOptionOk;
    }
  }
  return nullptr;
}

void IisRewriteOptions::Later() {
  if (IsDirective(directive, "NotInTheHandler")) {}
}
`;

describe('parseIisHandledDirectives', () => {
  it('lists the names the IIS handler matches, in source order', () => {
    expect(parseIisHandledDirectives(IIS_SRC)).toEqual([
      'UsePerVHostStatistics',
      'MessageBufferSize',
      'NumRewriteThreads',
      'NumExpensiveRewriteThreads',
      'CreateSharedMemoryMetadataCache',
    ]);
  });

  it('skips commented-out branches, argument checks and other functions', () => {
    const names = parseIisHandledDirectives(IIS_SRC);
    expect(names).not.toContain('InstallCrashHandler');
    expect(names).not.toContain('ForceCaching');
    expect(names).not.toContain('auto');
    expect(names).not.toContain('diagnose');
    expect(names).not.toContain('NotInTheHandler');
  });

  it('returns nothing when the handler is gone', () => {
    expect(parseIisHandledDirectives('int main() {}\n')).toEqual([]);
  });
});

describe('parseIisSingleWords', () => {
  it('lists the one-word lines, which do not include standby', () => {
    const src = `
RewriteOptions::OptionSettingResult IisRewriteOptions::ParseAndSetOptions0(
    StringPiece directive, GoogleString* msg, MessageHandler* handler) {
  if (IsDirective(directive, "diagnose")) {
    REDUCE_LOG=false;
  } else if (IsDirective(directive, "on")) {
  } else if (IsDirective(directive, "off")) {
  } else if (IsDirective(directive, "unplugged")) {
  }
  return RewriteOptions::kOptionOk;
}
`;
    expect(parseIisSingleWords(src)).toEqual(['diagnose', 'on', 'off', 'unplugged']);
    expect(parseIisSingleWords('int main() {}\n')).toEqual([]);
  });

  it('gives the switch on IIS without standby in the generated data', () => {
    const master = directives.find((d) => d.name === 'ModPagespeed');
    expect(master?.syntax.iis).toBe('pagespeed on|off|unplugged');
    expect(master?.syntax.nginx).toBe('pagespeed on|off|unplugged|standby;');
  });
});

describe('IIS directives outside the option table', () => {
  it('lists UseEventLog and diagnose for IIS only', () => {
    const eventLog = directives.find((d) => d.name === 'UseEventLog');
    expect(eventLog?.syntax.iis).toBe('pagespeed UseEventLog on|off');
    expect(eventLog?.default).toBe('off');
    expect(eventLog?.platforms).toEqual(['iis']);
    const diagnose = directives.find((d) => d.name === 'diagnose');
    expect(diagnose?.syntax.iis).toBe('pagespeed diagnose');
    expect(diagnose?.default).toBeNull();
    expect(diagnose?.platforms).toEqual(['iis']);
  });
});

describe('IIS scope lists', () => {
  it('reads server_only_options and main_only_options', () => {
    expect(parseStringArray(IIS_SRC, 'server_only_options')).toEqual([
      'FetcherTimeoutMs',
      'MessageBufferSize',
      'NumRewriteThreads',
      'UseNativeFetcher',
    ]);
    expect(parseStringArray(IIS_SRC, 'main_only_options')).toEqual([
      'UseNativeFetcher',
      'NativeFetcherMaxKeepaliveRequests',
    ]);
  });
});
