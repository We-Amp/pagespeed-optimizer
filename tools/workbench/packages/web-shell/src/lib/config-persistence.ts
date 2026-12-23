// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

// ---------------------------------------------------------------------------
// Config export/import and snapshot management for the config panel.
// ---------------------------------------------------------------------------

import type { ConfigResponse } from '@pagespeed/api-client';
import { exportJson, timestampedFilename } from './export';
import { changedFields } from './config-presets';
import { IGNORED_SETTINGS, WORKER_CLI_FLAGS, shellQuote } from './worker-cli-flags';

// ---------------------------------------------------------------------------
// Export file format
// ---------------------------------------------------------------------------

/** The shape of a `.pagespeed.json` export file. */
export interface ConfigExportFile {
  /** File format identifier. */
  format: 'pagespeed-config';
  /** Export format version (for forward-compat). */
  version: 1;
  /** ISO-8601 timestamp when the file was exported. */
  exported_at: string;
  /** Optional user-provided description. */
  description: string;
  /** The full config state at the time of export. */
  config: ConfigResponse;
}

// ---------------------------------------------------------------------------
// Settings renamed when their default changed to off
// ---------------------------------------------------------------------------

const RENAMED_FEATURES = [
  ['enable_image_dimensions', 'disable_image_dimensions'],
  ['enable_script_deferral', 'disable_script_deferral'],
] as const;

/**
 * Drop the former `disable_…` names from a saved config, so that applying it
 * cannot switch a feature on that nobody chose.
 *
 * Every export and snapshot lists all settings. One written while these two
 * features were on by default says `disable_…: false` in each case, so that
 * value is no choice and the current setting is kept. `true` was a choice and
 * is carried over to the new name.
 */
export function withoutFormerNames(config: ConfigResponse): ConfigResponse {
  const result: Record<string, unknown> = { ...config };
  for (const [name, former] of RENAMED_FEATURES) {
    if (result[name] === undefined && result[former] === true) {
      result[name] = false;
    }
    delete result[former];
  }
  return result as unknown as ConfigResponse;
}

// ---------------------------------------------------------------------------
// Export functionality
// ---------------------------------------------------------------------------

/**
 * Export the current config as a `.pagespeed.json` file download.
 */
export function exportConfigFile(
  config: ConfigResponse,
  description: string = '',
): void {
  const payload: ConfigExportFile = {
    format: 'pagespeed-config',
    version: 1,
    exported_at: new Date().toISOString(),
    description,
    config,
  };
  const filename = timestampedFilename('pagespeed-config', 'pagespeed.json');
  exportJson(payload, filename);
}

/** The settings that differ from `defaults`, each under one name. */
function changedSettings(
  config: ConfigResponse,
  defaults: Partial<ConfigResponse>,
): Array<[string, unknown]> {
  const current: Partial<ConfigResponse> = withoutFormerNames(config);
  // The legacy form of html_mode, which decides when both are present.
  if (current.html_mode !== undefined) delete current.disable_html;
  return Object.entries(
    changedFields(current as ConfigResponse, defaults as ConfigResponse),
  );
}

/** Whether a setting has no value, such as a number field that was emptied. */
function isEmpty(value: unknown): boolean {
  return value === null || value === undefined || value === '' || Number.isNaN(value);
}

/**
 * Generate the worker's command-line flags for the settings that differ from
 * defaults, one per line, to paste into a shell. Settings that have no flag or
 * no value are not in it; see `settingsWithoutCliFlag` and
 * `settingsWithoutValue`.
 */
export function generateCliFlags(
  config: ConfigResponse,
  defaults: Partial<ConfigResponse>,
): string {
  const flags: string[] = [];
  for (const [key, value] of changedSettings(config, defaults)) {
    if (isEmpty(value)) continue;
    const flag = WORKER_CLI_FLAGS[key];
    if (typeof flag === 'string') {
      flags.push(`${flag} ${shellQuote(String(value))}`);
    } else {
      const bare = value ? flag?.on : flag?.off;
      if (bare) flags.push(bare);
    }
  }
  return flags.join(' \\\n  ');
}

/**
 * The settings that differ from defaults but cannot be set with a flag, only
 * in the worker's config file. Deprecated settings without effect are left out.
 */
export function settingsWithoutCliFlag(
  config: ConfigResponse,
  defaults: Partial<ConfigResponse>,
): string[] {
  return changedSettings(config, defaults)
    .filter(([, value]) => !isEmpty(value))
    .map(([key]) => key)
    .filter((key) => !(key in WORKER_CLI_FLAGS) && !IGNORED_SETTINGS.has(key));
}

/** The settings that were emptied, so that there is nothing to write. */
export function settingsWithoutValue(
  config: ConfigResponse,
  defaults: Partial<ConfigResponse>,
): string[] {
  return changedSettings(config, defaults)
    .filter(([key, value]) => isEmpty(value) && !IGNORED_SETTINGS.has(key))
    .map(([key]) => key);
}

/**
 * Copy text to the clipboard. SSR-safe.
 * Returns true on success, false on failure or SSR.
 */
export async function copyToClipboard(text: string): Promise<boolean> {
  if (typeof navigator === 'undefined' || !navigator.clipboard) return false;
  try {
    await navigator.clipboard.writeText(text);
    return true;
  } catch {
    return false;
  }
}

// ---------------------------------------------------------------------------
// Import functionality
// ---------------------------------------------------------------------------

/** Result of validating an imported config file. */
export interface ImportValidationResult {
  valid: boolean;
  config: ConfigResponse | null;
  description: string;
  exported_at: string;
  errors: string[];
}

/** Known keys and their expected types for ConfigResponse. */
const CONFIG_KEY_TYPES: Record<string, 'number' | 'boolean' | 'string'> = {
  jpeg_quality: 'number',
  webp_quality: 'number',
  avif_quality: 'number',
  savedata_jpeg_quality: 'number',
  savedata_webp_quality: 'number',
  savedata_avif_quality: 'number',
  mobile_width: 'number',
  tablet_width: 'number',
  desktop_width: 'number',
  proactive_image_variants: 'boolean',
  proactive_viewport_variants: 'boolean',
  proactive_savedata_variants: 'boolean',
  proactive_density_variants: 'boolean',
  content_analysis: 'boolean',
  quality_verify: 'boolean',
  target_ssimulacra2: 'number',
  ssimulacra2_tolerance: 'number',
  html_mode: 'string',
  disable_html: 'boolean',
  disable_css: 'boolean',
  disable_js: 'boolean',
  enable_script_deferral: 'boolean',
  disable_script_deferral: 'boolean',
  disable_image: 'boolean',
  disable_lazy_load: 'boolean',
  enable_image_dimensions: 'boolean',
  disable_image_dimensions: 'boolean',
  disable_lcp_preload: 'boolean',
  disable_preconnect_injection: 'boolean',
  enable_speculation_rules: 'boolean',
  enable_font_preload: 'boolean',
  disable_css_import_flattening: 'boolean',
  gzip_level: 'number',
  brotli_level: 'number',
  max_url_length: 'number',
  max_html_size: 'number',
  max_css_size: 'number',
  max_js_size: 'number',
  max_image_size: 'number',
  svg_preset: 'number',
  svg_fidelity_threshold: 'number',
  svg_timeout_ms: 'number',
  enable_browser_analysis: 'boolean',
  chrome_binary: 'string',
  chrome_recycle_interval: 'number',
  chrome_page_timeout: 'number',
  chrome_max_memory: 'number',
  enable_browser_critical_css: 'boolean',
  enable_browser_lazy_loading: 'boolean',
  enable_browser_lcp_preload: 'boolean',
  enable_browser_image_sizing: 'boolean',
  browser_queue_size: 'number',
  browser_profile_ttl: 'number',
  enable_warmup: 'boolean',
};

/**
 * Validate parsed JSON against the ConfigExportFile schema.
 * Returns the config if valid, or a list of errors.
 */
export function validateImport(data: unknown): ImportValidationResult {
  const errors: string[] = [];

  if (typeof data !== 'object' || data === null) {
    return {
      valid: false,
      config: null,
      description: '',
      exported_at: '',
      errors: ['File does not contain a valid JSON object.'],
    };
  }

  const obj = data as Record<string, unknown>;

  if (obj.format !== 'pagespeed-config') {
    errors.push(
      `Invalid format: expected "pagespeed-config", got "${String(obj.format)}".`,
    );
  }

  if (typeof obj.version !== 'number' || obj.version < 1) {
    errors.push(`Invalid or missing version field.`);
  }

  const description =
    typeof obj.description === 'string' ? obj.description : '';
  const exported_at =
    typeof obj.exported_at === 'string' ? obj.exported_at : '';

  if (typeof obj.config !== 'object' || obj.config === null) {
    errors.push('Missing or invalid "config" object.');
    return { valid: false, config: null, description, exported_at, errors };
  }

  const cfg = obj.config as Record<string, unknown>;

  // Validate each known key's type.
  for (const [key, expectedType] of Object.entries(CONFIG_KEY_TYPES)) {
    if (key in cfg) {
      const actualType = typeof cfg[key];
      if (actualType !== expectedType) {
        errors.push(
          `config.${key}: expected ${expectedType}, got ${actualType}.`,
        );
      }
    }
    // Missing keys are acceptable — they won't be patched.
  }

  if (errors.length > 0) {
    return { valid: false, config: null, description, exported_at, errors };
  }

  return {
    valid: true,
    config: withoutFormerNames(cfg as unknown as ConfigResponse),
    description,
    exported_at,
    errors: [],
  };
}

/**
 * Read and validate a `.pagespeed.json` file from a File input.
 */
export async function readConfigFile(
  file: File,
): Promise<ImportValidationResult> {
  try {
    const text = await file.text();
    const data = JSON.parse(text);
    return validateImport(data);
  } catch (err) {
    return {
      valid: false,
      config: null,
      description: '',
      exported_at: '',
      errors: [
        `Failed to parse file: ${err instanceof Error ? err.message : String(err)}`,
      ],
    };
  }
}

// ---------------------------------------------------------------------------
// Config Snapshots (localStorage)
// ---------------------------------------------------------------------------

export interface ConfigSnapshot {
  /** Unique identifier (timestamp-based). */
  id: string;
  /** User-provided name. */
  name: string;
  /** ISO-8601 timestamp. */
  created_at: string;
  /** The full config at snapshot time. */
  config: ConfigResponse;
}

const SNAPSHOTS_STORAGE_KEY = 'pagespeed-config-snapshots';

/**
 * Load all saved snapshots from localStorage.
 */
export function loadSnapshots(): ConfigSnapshot[] {
  if (typeof window === 'undefined') return [];
  try {
    const raw = localStorage.getItem(SNAPSHOTS_STORAGE_KEY);
    if (!raw) return [];
    const parsed = JSON.parse(raw);
    if (!Array.isArray(parsed)) return [];
    return parsed as ConfigSnapshot[];
  } catch {
    return [];
  }
}

/**
 * Save all snapshots to localStorage.
 */
export function saveSnapshots(snapshots: ConfigSnapshot[]): void {
  if (typeof window === 'undefined') return;
  localStorage.setItem(SNAPSHOTS_STORAGE_KEY, JSON.stringify(snapshots));
}

/**
 * Create a new snapshot from the current config.
 */
export function createSnapshot(
  name: string,
  config: ConfigResponse,
): ConfigSnapshot {
  return {
    id: `snap-${Date.now()}-${Math.random().toString(36).slice(2, 8)}`,
    name,
    created_at: new Date().toISOString(),
    config: { ...config },
  };
}

/**
 * Add a new snapshot and persist.
 */
export function addSnapshot(
  name: string,
  config: ConfigResponse,
): ConfigSnapshot[] {
  const snapshots = loadSnapshots();
  const snap = createSnapshot(name, config);
  snapshots.unshift(snap);
  saveSnapshots(snapshots);
  return snapshots;
}

/**
 * Delete a snapshot by ID and persist.
 */
export function deleteSnapshot(id: string): ConfigSnapshot[] {
  const snapshots = loadSnapshots().filter((s) => s.id !== id);
  saveSnapshots(snapshots);
  return snapshots;
}

// ---------------------------------------------------------------------------
// Snapshot comparison / diff
// ---------------------------------------------------------------------------

export interface ConfigDiffEntry {
  key: keyof ConfigResponse;
  label: string;
  valueA: unknown;
  valueB: unknown;
}

/**
 * Compute a diff between two config snapshots.
 * Returns only the fields that differ.
 */
export function diffSnapshots(
  a: ConfigResponse,
  b: ConfigResponse,
): ConfigDiffEntry[] {
  const entries: ConfigDiffEntry[] = [];
  for (const key of Object.keys(a) as Array<keyof ConfigResponse>) {
    if (a[key] !== b[key]) {
      entries.push({
        key,
        label: formatFieldLabel(key),
        valueA: a[key],
        valueB: b[key],
      });
    }
  }
  return entries;
}

/**
 * Convert a snake_case field key to a human-readable label.
 */
function formatFieldLabel(key: string): string {
  return key
    .replace(/_/g, ' ')
    .replace(/\b\w/g, (c) => c.toUpperCase());
}
