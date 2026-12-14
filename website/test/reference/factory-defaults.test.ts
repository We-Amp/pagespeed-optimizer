// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// factory-defaults.test.ts — the process-level directives (MessageBufferSize,
// NumRewriteThreads, UseNativeFetcher ...) set a driver-factory member, not a
// registered option, so the reference generator reads their default from the
// member's initializer in the factory constructor.

import { describe, it, expect } from 'vitest';
import { factoryInitValue, memberInitializer } from '../../scripts/generate-references.mjs';

const CTOR = `
SystemRewriteDriverFactory::SystemRewriteDriverFactory(int port)
    : RewriteDriverFactory(process_context, thread_system),
      message_buffer_size_(0),
      // A comment with use_per_vhost_statistics_(false) in it.
      static_asset_prefix_("/pagespeed_static/"),
      use_per_vhost_statistics_(true),
      configured_rewrite_threads_(kAutoThreadCount) {
}
`;

const IIS_SETTINGS = `
struct global_settings {
  global_settings()
    : use_native_fetcher(false)
    , message_buffer_size(1024*128)
    , num_rewrite_threads(0)
  {
  }
};
`;

describe('memberInitializer', () => {
  it('reads a member initializer and skips comments', () => {
    expect(memberInitializer(CTOR, 'message_buffer_size_')).toBe('0');
    expect(memberInitializer(CTOR, 'use_per_vhost_statistics_')).toBe('true');
    expect(memberInitializer(CTOR, 'static_asset_prefix_')).toBe('"/pagespeed_static/"');
  });

  it('reads a leading-comma initializer list', () => {
    expect(memberInitializer(IIS_SETTINGS, 'use_native_fetcher')).toBe('false');
    expect(memberInitializer(IIS_SETTINGS, 'message_buffer_size')).toBe('1024*128');
  });

  it('returns null for a member that is not initialized', () => {
    expect(memberInitializer(CTOR, 'install_crash_handler_')).toBeNull();
  });
});

describe('factoryInitValue', () => {
  it('spells booleans as on and off', () => {
    expect(factoryInitValue('true')).toBe('on');
    expect(factoryInitValue('false')).toBe('off');
  });

  it('evaluates integer literals and products', () => {
    expect(factoryInitValue('0')).toBe('0');
    expect(factoryInitValue('1024*128')).toBe('131072');
  });

  it('maps 0 and kAutoThreadCount to auto for the thread counts', () => {
    expect(factoryInitValue('0', 'auto')).toBe('auto');
    expect(factoryInitValue('kAutoThreadCount', 'auto')).toBe('auto');
    expect(factoryInitValue('SystemProcessOptions::kAutoThreadCount')).toBe('auto');
  });

  it('reads string literals and known enum tokens', () => {
    expect(factoryInitValue('"/pagespeed_static/"')).toBe('/pagespeed_static/');
    expect(factoryInitValue('ProcessScriptVariablesMode::kOff')).toBe('off');
  });

  it('returns null for anything else', () => {
    expect(factoryInitValue('process_context->settings()->use_native_fetcher')).toBeNull();
    expect(factoryInitValue('kUnknownThing')).toBeNull();
  });
});
