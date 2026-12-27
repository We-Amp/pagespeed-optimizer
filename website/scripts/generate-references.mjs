// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.
//
// generate-references.mjs — derives the configuration and filter reference
// data from the product's SOURCE, so the reference pages cannot drift from
// what the binaries accept.
//
//   mod_pagespeed tree (--module-src, checked out at the tag in
//   src/data/reference/source-pin.json)
//     net/instaweb/rewriter/rewrite_options_properties.inc  option table
//     net/instaweb/rewriter/rewrite_options.cc              explicit registrations,
//                                                           name constants, filter
//                                                           tables and sets
//     pagespeed/system/system_rewrite_options.cc            server-level options
//     pagespeed/system/system_rewrite_driver_factory.cc     process-level directives
//     pagespeed/system/system_process_options.cc            (2.10.0 and later)
//     pagespeed/apache/apache_config.cc, mod_instaweb.cc    Apache-only options,
//     pagespeed/apache/apache_directive_table.h             (the command table, 2.10.0 and later)
//                                                           the static command table
//     pagespeed/nginx/ngx_rewrite_options.cc                nginx-only options
//     pagespeed/iis/iis_rewrite_options.cpp                 IIS-only options
//     net/instaweb/rewriter/rewrite_filter_names.gperf      filter names
//   this tree
//     src/worker/main.cc                                    worker usage text
//     src/worker/config_file.cc, worker.h                   pagespeed.json keys
//     src/nginx/ngx_pagespeed_module.cc                     thin-module directives
//     website/src/data/examples.ts                          demo per filter
//     website/src/data/reference/filters-overlay.json       category and risk
//     website/src/data/reference/directives-overlay.json    prose for directives
//                                                           whose source text is
//                                                           only a syntax hint
//     => website/src/data/reference/{module-directives,worker-flags,
//        thin-module-directives,filters}.json + source-pin.json
//
// A field the source does not state is emitted as null, never guessed.
//
// Usage:
//   node scripts/generate-references.mjs --module-src ../../mod_pagespeed
//   node scripts/generate-references.mjs --module-src DIR --out /tmp/ref   # CI diff
//   node scripts/generate-references.mjs --module-src DIR --check          # exit 1 on drift

import { readFileSync, writeFileSync, mkdirSync, existsSync } from 'node:fs';
import { execFileSync } from 'node:child_process';
import { fileURLToPath } from 'node:url';
import { dirname, resolve, join } from 'node:path';
import {
  parseWorkerUsage,
  parseConfigKeys,
  parseThinModuleDirectives,
  parseConstants,
  parseEnumConstants,
  localInitializer,
  resolveDefault,
  parsePropertiesInc,
  parsePropertyCalls,
  parseDeprecatedProperties,
  parseApacheCommandTable,
  parseStringArray,
  parseIisHandledDirectives,
  parseIisSingleWords,
  parseNamedStrings,
  parseProcessOptionNames,
  parseAcceptedValues,
  parseFilterNames,
  parseFilterVector,
  parseFilterSet,
  parseDeprecatedFilterNotes,
  parseFilterAliases,
  stripComments,
  literalString,
} from './lib/reference-parsers.mjs';

const __dirname = dirname(fileURLToPath(import.meta.url));
export const WEBSITE_ROOT = resolve(__dirname, '..');
export const REPO_ROOT = resolve(WEBSITE_ROOT, '..');
export const REFERENCE_DIR = resolve(WEBSITE_ROOT, 'src/data/reference');
export const MODULE_REPO_URL = 'https://github.com/We-Amp/mod_pagespeed';
export const THIS_REPO_URL = 'https://github.com/We-Amp/pagespeed-optimizer';

export const OUTPUTS = [
  'source-pin.json',
  'module-directives.json',
  'worker-flags.json',
  'config-keys.json',
  'thin-module-directives.json',
  'filters.json',
];

// ---------------------------------------------------------------------------
// Scope → context tables (RewriteOptions::OptionScope, mod_instaweb.cc
// FillInApacheCommand, NgxRewriteOptions::GetOptionScope)
// ---------------------------------------------------------------------------

export const SCOPE_BY_TOKEN = {
  kQueryScope: 'query',
  kDirectoryScope: 'directory',
  // Directory scope from a configuration file only: the same places, but never
  // from a remote configuration or a URL (mod_pagespeed 2.14.0 and later).
  kConfigFileScope: 'directory',
  kServerScope: 'server',
  kLegacyProcessScope: 'legacy-process',
  kProcessScopeStrict: 'process',
};

export const CONTEXT_BY_SCOPE = {
  query: {
    apache: ['server config', 'virtual host', 'directory', '.htaccess'],
    nginx: ['http', 'server', 'location'],
    query: true,
  },
  directory: {
    apache: ['server config', 'virtual host', 'directory', '.htaccess'],
    nginx: ['http', 'server', 'location'],
    query: false,
  },
  server: { apache: ['server config', 'virtual host'], nginx: ['http', 'server'], query: false },
  'legacy-process': {
    apache: ['server config', 'virtual host (tolerated)'],
    nginx: ['http'],
    query: false,
  },
  process: { apache: ['server config'], nginx: ['http'], query: false },
  // The fetch directives (MapOriginDomain and friends): directory scope, but
  // Apache refuses them in .htaccess (RSRC_CONF | ACCESS_CONF).
  'directory-no-htaccess': {
    apache: ['server config', 'virtual host', 'directory'],
    nginx: ['http', 'server', 'location'],
    query: false,
  },
};

// IIS reads every directive from pagespeed.config; IisConfiguration refuses a
// directive whose IisRewriteOptions::GetOptionScope is above directory scope
// inside a match rule (iis_configuration.cpp).
const IIS_CONTEXT_BY_SCOPE = {
  query: ['pagespeed.config', 'match rules'],
  directory: ['pagespeed.config', 'match rules'],
  server: ['pagespeed.config, outside match rules'],
  'legacy-process': ['pagespeed.config, outside match rules'],
  process: ['pagespeed.config, outside match rules'],
};

// Directives that IIS accepts inside a match rule but reads only from the
// configuration of the site (ps_determine_remote_options, iis_misc.cpp).
const IIS_SITE_CONFIG_ONLY = new Set(['RemoteConfigurationUrl']);

// The same on nginx, which accepts them in a location (ps_determine_remote_options,
// ngx_pagespeed.cc).
const NGINX_SERVER_CONFIG_ONLY = new Set(['RemoteConfigurationUrl']);

// Directives that Apache ignores in .htaccess, with a log line
// (RewriteOptions::IsServerWideChoice).
const APACHE_IGNORED_IN_HTACCESS = new Set([
  'CacheFragment',
  'DownstreamCachePurgeLocationPrefix',
  'ProxySuffix',
  'RemoteConfigurationUrl',
]);

// Enum-valued defaults that are enumerator tokens without a numeric definition.
const ENUM_DEFAULTS = new Map([
  ['kPassThrough', 'PassThrough'],
  ['kCoreFilters', 'CoreFilters'],
  ['kOptimizeForBandwidth', 'OptimizeForBandwidth'],
  ['kAllFilters', 'AllFilters'],
  ['kEnabledOn', 'on'],
  ['kEnabledOff', 'off'],
  ['kEnabledStandby', 'standby'],
  ['kEnabledUnplugged', 'unplugged'],
  ['kLazyloadImagesModeAuto', 'auto'],
  ['kLazyloadImagesModeNative', 'native'],
  ['kLazyloadImagesModeJs', 'js'],
  ['kRulePackModeReport', 'report'],
  ['kRulePackModeEnforce', 'enforce'],
  ['kDaemonHtmlCacheOff', 'off'],
  ['kDaemonHtmlCacheReportOnly', 'report-only'],
  ['kDaemonHtmlCacheServeScopeAgents', 'agents'],
  ['kDaemonHtmlCacheServeScopeAll', 'all'],
  ['kDaemonHtmlCacheCredentialedAnonymousOnly', 'anonymous-only'],
  ['kDaemonHtmlCacheCredentialedExplicitPublic', 'explicit-public'],
]);

// Options that take none, all or a list of words, stored as a bit mask, with
// the default as it is written in a configuration (null: not set, which is
// not the same as any of the values). The words are in the help text.
export const KEYWORD_LIST_DEFAULTS = new Map([
  ['BlockPurges', null],
  ['IgnoreClientDirectives', 'reload-files'],
]);

// Options whose registered default stands for "not set" and is refused in a
// configuration line: the registered value, and what the module does without
// a line.
export const UNWRITABLE_DEFAULTS = new Map([
  [
    'DaemonHtmlCacheGrace',
    {
      registered: '-1',
      note: 'not set: 3600 under `DaemonHtmlCacheServeScope agents`, 0 under `all`. `-1` is not a value you can write.',
    },
  ],
]);

// Options the module registers for its own use. nginx and IIS look a name up in
// the option table and so accept a line with one, but no configuration should:
// DaemonHtmlCachePolicyRefused records a refused DaemonHtmlCachePolicy line,
// and any value keeps the site's HTML cache from storing and serving.
export const INTERNAL_OPTIONS = new Set(['DaemonHtmlCachePolicyRefused']);

// Options whose accepted values are parsed by a dedicated function; the
// generator reads the literals that function compares against.
const ENUM_PARSERS = [
  ['RewriteLevel', 'bool RewriteOptions::ParseRewriteLevel('],
  ['EnableRewriting', 'EnabledEnum* value)'],
  ['LazyloadImagesMode', 'LazyloadImagesMode* value)'],
  ['RulePackMode', 'RulePackMode* value)'],
  ['DaemonHtmlCache', 'DaemonHtmlCacheMode* value)'],
];

// Argument shapes of the directives that are not registered options. The
// handlers in RewriteOptions::ParseAndSetOptionFromName{1,2,3},
// SystemRewriteOptions::ParseAndSetOptionFromName2 and
// SystemRewriteDriverFactory::ParseAndSetOption{1,2} take positional
// arguments; the Apache command table states their arity, this map states
// what each position is (the Apache help text is the source for most).
const DIRECTIVE_ARGS = {
  Allow: 'wildcard',
  Disallow: 'wildcard',
  Domain: 'domain',
  EnableFilters: 'filter[,filter...]',
  DisableFilters: 'filter[,filter...]',
  ForbidFilters: 'filter[,filter...]',
  ExperimentVariable: 'slot',
  ExperimentSpec: 'spec',
  RetainComment: 'wildcard',
  BlockingRewriteRefererUrls: 'wildcard',
  PermitIdsForCssCombining: 'wildcard',
  ProxySuffix: 'suffix',
  DownstreamCachePurgeLocationPrefix: 'host:port/path',
  AddResourceHeader: 'name value',
  CustomFetchHeader: 'name value',
  LoadFromFile: 'url_prefix filename_prefix',
  LoadFromFileMatch: 'url_regexp filename_prefix',
  LoadFromFileRule: 'Allow|Disallow filename_prefix',
  LoadFromFileRuleMatch: 'Allow|Disallow filename_regexp',
  MapOriginDomain: 'to_domain from_domain[,from_domain...] [host_header]',
  MapProxyDomain: 'proxy_domain origin_domain [to_domain]',
  MapRewriteDomain: 'to_domain from_domain[,from_domain...]',
  ShardDomain: 'from_domain shard_domain[,shard_domain...]',
  UrlValuedAttribute: 'element attribute category',
  Library: 'bytes md5 canonical_url',
  CreateSharedMemoryMetadataCache: 'name size_kb',
  StatisticsDomains: 'Allow|Disallow domain_wildcard',
  GlobalStatisticsDomains: 'Allow|Disallow domain_wildcard',
  MessagesDomains: 'Allow|Disallow domain_wildcard',
  ConsoleDomains: 'Allow|Disallow domain_wildcard',
  AdminDomains: 'Allow|Disallow domain_wildcard',
  GlobalAdminDomains: 'Allow|Disallow domain_wildcard',
  StaticAssetPrefix: 'url_prefix',
  UsePerVHostStatistics: 'on|off',
  InstallCrashHandler: 'on|off',
  NumRewriteThreads: 'auto|number',
  NumExpensiveRewriteThreads: 'auto|number',
  ForceCaching: 'on|off',
  ListOutstandingUrlsOnError: 'on|off',
  MessageBufferSize: 'bytes',
  TrackOriginalContentLength: 'on|off',
  ExperimentalMeasurementProxy: 'https://root.domain password',
  UseNativeFetcher: 'on|off',
  NativeFetcherMaxKeepaliveRequests: 'number',
  ProcessScriptVariables: 'on|off|all',
  ClearInheritedScripts: '',
  RulePackTrustKey: 'key_id base64_public_key',
};

// nginx-only directives handled directly in NgxRewriteOptions::ParseAndSetOptions
// (they configure the driver factory, not a RewriteOptions property, so the
// source carries no help string for them; these descriptions summarize the
// handler code).
const NGINX_ONLY_DIRECTIVES = [
  {
    name: 'UseNativeFetcher',
    scope: 'process',
    description:
      "Use nginx's own event-driven fetcher for the resource fetches the module makes, instead of the built-in fetcher, which uses libcurl.",
  },
  {
    name: 'NativeFetcherMaxKeepaliveRequests',
    scope: 'process',
    description:
      'Maximum number of requests the native fetcher sends over one keep-alive connection before it opens a new one (a positive integer).',
  },
  {
    name: 'ProcessScriptVariables',
    scope: 'process',
    description:
      'Evaluate nginx script variables ($var) in pagespeed directive arguments at request time: off, on (the LoadFromFile*, EnableFilters, DisableFilters, DownstreamCache* and ShardDomain directives) or all (every query- and directory-scoped option too). Settable once, at the top level.',
  },
  {
    name: 'ClearInheritedScripts',
    scope: 'directory',
    description: null,
  },
];

// IIS-only directives handled by name in iis_rewrite_options.cpp, in
// IisRewriteOptions::ParseAndSetOptions or a function it calls. They set a
// process global, not a RewriteOptions property, so the source carries no help
// string; the description summarizes the handler and the code that reads the
// global (IisAdminAccessAllowed in iis_local_request.h, WriteModuleEvent in
// iis_event_log.cc). `global` names the bool the handler sets, whose
// initializer (in `globalFile`, or else in iis_rewrite_options.cpp) is the
// default; a word without a value has none. `test` is the comparison that
// handles the name, where it is not `IsDirective(directive, "<name>")`. The
// scope is what GetOptionScope returns for a name on none of its lists.
const IIS_ONLY_DIRECTIVES = [
  {
    name: 'InfoUrlsLocalOnly',
    global: 'INFO_URLS_LOCAL_ONLY',
    scope: 'directory',
    // The handler sets a process global when the line is read, so the match
    // rule the line sits under does not limit it.
    contextIis: ['pagespeed.config (a match rule does not limit it)'],
    description:
      "Serve the admin (including cache purge), statistics, console and message pages to local requests only. With off, they are served to every request, unless an allowlist (AdminDomains, StatisticsDomains, ConsoleDomains, MessagesDomains, GlobalAdminDomains and GlobalStatisticsDomains) is set for that page; the request's host name (its Host header) must then match it. A request whose host name is on a configured allowlist is served even when it is not local. The value applies to the whole IIS process, not to one site.",
  },
  {
    name: 'UseEventLog',
    test: 'StringCaseEqual(name, "UseEventLog")',
    global: 'logToEventLog',
    globalFile: 'pagespeed/iis/iis_message_handler.cpp',
    scope: 'directory',
    contextIis: ['pagespeed.config (a match rule does not limit it)'],
    description:
      "Write the module's warnings and errors to the Windows Application event log, with the source PageSpeed. Fatal errors and problems with the optimizer service are written there regardless. The value applies to the whole IIS worker process, not to one site.",
  },
  {
    name: 'diagnose',
    noValue: true,
    scope: 'directory',
    contextIis: ['pagespeed.config (a match rule does not limit it)'],
    description:
      'Turn on debug output, which you can read with DebugView, for every site in the same worker process. Remove the line and recycle the application pool when you are done.',
  },
];

// Directives IisRewriteOptions::ParseAndSetOptions handles by name that are
// shared with other ports: they set a field of the IIS process settings
// (global_settings, iis_configuration.h) that the IIS driver factory applies,
// so they work on IIS. IIS is marked on the existing entry.
const IIS_HANDLED_SHARED = ['MessageBufferSize', 'NumRewriteThreads', 'NumExpensiveRewriteThreads'];
// Names the same handler accepts that change nothing on IIS, so they are not
// marked as IIS directives: two log that they have no effect, and
// UseNativeFetcher selects between two branches of
// IisRewriteDriverFactory::AllocateFetcher that build the same WinHTTP fetcher.
const IIS_HANDLED_NO_EFFECT = [
  'UsePerVHostStatistics',
  'CreateSharedMemoryMetadataCache',
  'UseNativeFetcher',
];

// Process-level directives that set a driver-factory member rather than a
// RewriteOptions property, so no option registration states their default.
// The member's initializer in the factory constructor does. `apache` names a
// setter the Apache factory constructor calls to change it; `iis` names the
// field of the IIS process settings (global_settings) the IIS factory applies.
// `zero` is how the directive reads the value 0.
const SYSTEM_FACTORY_CC = 'pagespeed/system/system_rewrite_driver_factory.cc';
const NGX_FACTORY_CC = 'pagespeed/nginx/ngx_rewrite_driver_factory.cc';
const IIS_SETTINGS_H = 'pagespeed/iis/iis_configuration.h';
const FACTORY_DEFAULTS = [
  {
    name: 'MessageBufferSize',
    file: SYSTEM_FACTORY_CC,
    member: 'message_buffer_size_',
    iis: 'message_buffer_size',
  },
  {
    name: 'TrackOriginalContentLength',
    file: SYSTEM_FACTORY_CC,
    member: 'track_original_content_length_',
  },
  {
    name: 'ListOutstandingUrlsOnError',
    file: SYSTEM_FACTORY_CC,
    member: 'list_outstanding_urls_on_error_',
  },
  { name: 'StaticAssetPrefix', file: SYSTEM_FACTORY_CC, member: 'static_asset_prefix_' },
  {
    name: 'UsePerVHostStatistics',
    file: SYSTEM_FACTORY_CC,
    member: 'use_per_vhost_statistics_',
    apache: 'set_use_per_vhost_statistics',
  },
  { name: 'InstallCrashHandler', file: SYSTEM_FACTORY_CC, member: 'install_crash_handler_' },
  {
    name: 'NumRewriteThreads',
    file: SYSTEM_FACTORY_CC,
    member: 'configured_rewrite_threads_',
    iis: 'num_rewrite_threads',
    zero: 'auto',
  },
  {
    name: 'NumExpensiveRewriteThreads',
    file: SYSTEM_FACTORY_CC,
    member: 'configured_expensive_rewrite_threads_',
    iis: 'num_expensive_rewrite_threads',
    zero: 'auto',
  },
  {
    name: 'ForceCaching',
    file: 'net/instaweb/rewriter/rewrite_driver_factory.cc',
    member: 'force_caching_',
  },
  { name: 'UseNativeFetcher', file: NGX_FACTORY_CC, member: 'use_native_fetcher_' },
  {
    name: 'NativeFetcherMaxKeepaliveRequests',
    file: NGX_FACTORY_CC,
    member: 'native_fetcher_max_keepalive_requests_',
  },
  {
    name: 'ProcessScriptVariables',
    file: NGX_FACTORY_CC,
    member: 'process_script_variables_mode_',
  },
];

// Initializer tokens of those members that are not literals.
const FACTORY_INIT_TOKENS = new Map([
  // SystemProcessOptions::kAutoThreadCount (0): size the pool automatically.
  ['kAutoThreadCount', 'auto'],
  ['ProcessScriptVariablesMode::kOff', 'off'],
]);

/**
 * The directive spelling of a constructor initializer, or null when it is
 * not a literal this generator knows how to read.
 */
export function factoryInitValue(init, zero) {
  const tok = init.trim().replace(/^(?:SystemRewriteDriverFactory|SystemProcessOptions)::/, '');
  if (FACTORY_INIT_TOKENS.has(tok)) return FACTORY_INIT_TOKENS.get(tok);
  if (tok === 'true') return 'on';
  if (tok === 'false') return 'off';
  const str = literalString(tok);
  if (str !== null) return str;
  if (/^\d+(?:\s*\*\s*\d+)*$/.test(tok)) {
    const n = tok.split('*').reduce((acc, f) => acc * Number(f.trim()), 1);
    return n === 0 && zero ? zero : String(n);
  }
  return null;
}

/** The initializer of `member` in a constructor initializer list, or null. */
export function memberInitializer(src, member) {
  const m = new RegExp(`[,:]\\s*${member}\\(([^()]*)\\)`).exec(stripComments(src));
  return m ? m[1] : null;
}

// An Apache help string that is only an argument-shape hint ("name size_kb",
// "<Allow|Disallow> domain_wildcard"), not a sentence.
function isSyntaxHint(help) {
  if (help === null) return false;
  const tokens = help.trim().split(/\s+/);
  return (
    tokens.length <= 6 &&
    tokens.every((t) => /^[<[]?[a-z_|:/.*[\]<>,-]+[>\]]?\*?$/.test(t)) &&
    /[_<[|]/.test(help)
  );
}

// ---------------------------------------------------------------------------
// Area classification (presentation only; deterministic, so the CI diff is
// stable). First matching rule wins; AREA_ORDER is the page order.
// ---------------------------------------------------------------------------

const AREA_RULES = [
  [
    'Enabling and filter selection',
    /^(ModPagespeed|EnableRewriting|RewriteLevel|EnableFilters|DisableFilters|ForbidFilters|ForbidAllDisabledFilters|Allow|Disallow|RewriteUncacheableResources|RewriteRandomDropPercentage|EnableAggressiveRewritersForMobile|RewriteDeadlinePerFlushMs)$/,
  ],
  [
    'Request handling and policy',
    /^(AddOptionsToUrls|AllowAllRequestOptions|AllowOptionsToBeSetByCookies|OptionCookiesDurationMs|RequestOptionOverride|UrlSigningKey|AcceptInvalidSignatures|HonorCsp|RespectVary|DisableRewriteOnNoTransform|ModifyCachingHeaders|XHeaderValue|SupportNoScriptEnabled|RespectXForwardedProto|ObliviousPagespeedUrls|AgentOptimize|AccessControlAllowOrigins|ServeXhrAccessControlHeaders|RejectBlacklisted|RejectBlacklistedStatusCode|StickyQueryParameters|PreserveSubresourceHints|InlineResourcesWithoutExplicitAuthorization|CombineAcrossPaths|TrackOriginalContentLength|DisableBackgroundFetchesForBots|HideRefererUsingMeta|ServeStaleIfFetchError|ServeStaleWhileRevalidateThresholdSec|AllowLoggingUrlsInLogRecord|ProxyAuth|ForceBuffering|ExperimentalProxyAllRequests|AddResourceHeader)$/,
  ],
  [
    'In-place resource optimization',
    /^(InPlace|Ipro|ProactiveResourceFreshening|ProactivelyFreshenUserFacingRequest|CacheSmallImagesUnrewritten|NoTransformOptimizedImages)/,
  ],
  [
    'Domains and URLs',
    /^(Domain|MapOriginDomain|MapProxyDomain|MapRewriteDomain|ShardDomain|DomainShardCount|DomainRewriteCookies|DomainRewriteHyperlinks|ClientDomainRewrite|ProxySuffix|LoadFromFile|UrlValuedAttribute|MaxSegmentLength|MaxUrlSize|PreserveUrlRelativity|CssPreserveURLs|ImagePreserveURLs|JsPreserveURLs|StaticAssetPrefix|StaticAssetCDN|RemoteConfiguration)/,
  ],
  ['Optimizer worker', /^Daemon/],
  ['Rule packs', /^RulePack/],
  ['Bot authentication and licensing', /^(WebBotAuth|RslCap)/],
  [
    'Statistics, console and logging',
    /(Statistics|AdminDomains|AdminPath|ConsoleDomains|ConsolePath|MessagesDomains|MessagesPath|MessageBufferSize|^Log|ListOutstandingUrlsOnError|InstallCrashHandler|ReportUnloadTime|SlowFileLatencyUs|StrictAdminAccess|UsePerVHostStatistics|MaxRewriteInfoLogSize|InfoUrlsLocalOnly|TreatProxiedRequestsAsLocal|AutoCreateLogDir|^UseEventLog$|^diagnose$)/,
  ],
  [
    'Images',
    /(Image|Jpeg|Webp|Avif|Png|Gif|Progressive|Responsive|Lazyload|Resize|Sprite|Srcset|Provenance)/i,
  ],
  ['CSS', /(Css|Font|Flatten|StyleAttribute)/],
  ['JavaScript', /(Js(?=[A-Z]|$)|Javascript|Script|Library|Noscript|SourceMap)/],
  [
    'Caching',
    /(Cache|Lru|Memcached|Redis|Shm|SharedMemory|Ttl|Expir|Purge|Downstream|Cyclone|Stale|Revalidat|ForceCaching|Freshen|MetadataL2)/i,
  ],
  [
    'Fetching and origins',
    /(Fetch|Ssl|Https|Slurp|Proxy|Timeout|Blocking|KeepAlive|NativeFetcher|Loopback|UnknownHosts)/i,
  ],
  [
    'HTML rewriting and page hints',
    /(Html|Comment|Whitespace|Quote|Elide|Head\b|Meta\b|Flush|Pedantic|Amp|Speculation|Preload|Prefetch|Preconnect|Lowercase|Beacon|Instrumentation|Critical|AboveTheFold|Mobil)/i,
  ],
  ['Threads and limits', /(Thread|AtOnce|Deadline|Limit|Buffer|Memory|Max|Min)/i],
  ['Experiments and analytics', /(Experiment|Analytics|SpeedTracking|Noop|Cookie)/i],
  ['Other', /./],
];

export const AREA_ORDER = ['Deprecated and ignored', ...AREA_RULES.map((r) => r[0])].filter(
  (a, i, arr) => arr.indexOf(a) === i,
);
// Deprecated entries render last.
AREA_ORDER.push(AREA_ORDER.shift());

function classify(d) {
  if (d.kind === 'deprecated' || d.kind === 'renamed' || d.name === 'If')
    return 'Deprecated and ignored';
  if (/^Deprecated and ignored/i.test(d.description ?? '')) return 'Deprecated and ignored';
  return AREA_RULES.find(([, re]) => re.test(d.name))[0];
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

function read(path) {
  return readFileSync(path, 'utf8');
}

function normalizeHelp(help) {
  if (help === null || help === undefined) return null;
  const text = help.replace(/\s+/g, ' ').trim();
  return text === '' ? null : text;
}

export function argsFor(type, enumValues) {
  switch (type) {
    case 'bool':
      return 'on|off';
    case 'int':
    case 'float':
      return 'number';
    case 'enum':
      return enumValues ? enumValues.join('|') : 'value';
    case 'keywords':
      return 'none|all|word[,word ...]';
    default:
      return 'value';
  }
}

function syntaxFor(name, args, platforms, master = false, argsIis = args) {
  const apache = master ? 'ModPagespeed' : `ModPagespeed${name}`;
  const nginx = master ? 'pagespeed' : `pagespeed ${name}`;
  const tail = args ? ` ${args}` : '';
  const syntax = {
    apache: platforms.includes('apache') ? `${apache}${tail}` : null,
    nginx: platforms.includes('nginx') ? `${nginx}${tail};` : null,
  };
  // IIS spells a directive like nginx, without the semicolon. Only the
  // IIS-only entries carry the key (see buildModuleDirectives).
  if (platforms.includes('iis')) syntax.iis = `${nginx}${argsIis ? ` ${argsIis}` : ''}`;
  return syntax;
}

function gitInfo(dir) {
  const run = (args) => {
    try {
      return execFileSync('git', ['-C', dir, ...args], { encoding: 'utf8' }).trim();
    } catch {
      return null;
    }
  };
  return { tag: run(['describe', '--tags', '--exact-match']), commit: run(['rev-parse', 'HEAD']) };
}

function loadOverlay(name, key) {
  const path = resolve(REFERENCE_DIR, name);
  return existsSync(path) ? (JSON.parse(read(path))[key] ?? {}) : {};
}

// ---------------------------------------------------------------------------
// Module directives
// ---------------------------------------------------------------------------

/**
 * Replaces one passage of a directive's help text that is wrong in the module
 * source at the pinned tag. `corrections` is { name: { from, to } }; the rest of
 * the text stays the source's own. Throws when `from` is not in the help text
 * exactly once: the source changed, so its new text has to be read. The check
 * covers that passage only, so read every correction again at each new module
 * tag: the behaviour it describes can change while the help text does not.
 */
export function applyHelpCorrections(byName, corrections) {
  for (const [name, { from, to }] of Object.entries(corrections)) {
    const d = byName.get(name);
    const parts = d?.descriptionSource === 'source' ? d.description.split(from) : [];
    if (parts.length !== 2) {
      throw new Error(
        `the correction for ${name} in directives-overlay.json no longer matches the module's ` +
          'help text: read the new text, then remove or update the correction',
      );
    }
    d.description = parts.join(to);
    d.descriptionSource = 'corrected';
  }
}

export function buildModuleDirectives(moduleSrc, warnings) {
  const p = (rel) => read(join(moduleSrc, rel));
  const rewriteOptionsCc = p('net/instaweb/rewriter/rewrite_options.cc');
  const rewriteOptionsH = p('net/instaweb/rewriter/public/rewrite_options.h');
  const propertiesInc = p('net/instaweb/rewriter/rewrite_options_properties.inc');
  const systemCc = p('pagespeed/system/system_rewrite_options.cc');
  const systemH = p('pagespeed/system/system_rewrite_options.h');
  const factoryCc = p('pagespeed/system/system_rewrite_driver_factory.cc');
  const apacheCc = p('pagespeed/apache/apache_config.cc');
  const modInstawebCc = p('pagespeed/apache/mod_instaweb.cc');
  // From mod_pagespeed 2.10.0 the Apache command table and the process-scope
  // option names live in their own files; earlier trees have neither.
  const pIfPresent = (rel) => (existsSync(join(moduleSrc, rel)) ? { rel, src: p(rel) } : null);
  const directiveTable = pIfPresent('pagespeed/apache/apache_directive_table.h') ?? {
    rel: 'pagespeed/apache/mod_instaweb.cc',
    src: modInstawebCc,
  };
  const processOptions = pIfPresent('pagespeed/system/system_process_options.cc');
  const ngxCc = p('pagespeed/nginx/ngx_rewrite_options.cc');
  const iisCc = p('pagespeed/iis/iis_rewrite_options.cpp');
  const overlay = loadOverlay('directives-overlay.json', 'directives');

  const constants = parseConstants([
    rewriteOptionsCc,
    rewriteOptionsH,
    systemCc,
    systemH,
    factoryCc,
    ...(processOptions ? [processOptions.src] : []),
    apacheCc,
    ngxCc,
    p('pagespeed/kernel/base/timer.h'),
    p('pagespeed/system/daemon_reader.h'),
    iisCc,
  ]);
  for (const [k, v] of [
    ...parseEnumConstants(p('pagespeed/kernel/http/http_names.h')),
    ...parseEnumConstants(p('net/instaweb/rewriter/public/experiment_util.h')),
  ]) {
    if (!constants.has(k)) constants.set(k, v);
  }

  const resolveName = (tok) => {
    const lit = literalString(tok);
    if (lit !== null) return lit;
    const bare = tok.trim().replace(/^(?:\w+::)+/, '');
    const c = constants.get(bare);
    if (c && c.kind === 'string') return c.value;
    if (/^k[A-Z]/.test(bare)) warnings.push(`unresolved option name constant: ${tok}`);
    return null;
  };

  const enumValuesByName = new Map(
    ENUM_PARSERS.map(([name, sig]) => [name, parseAcceptedValues(rewriteOptionsCc, sig)]),
  );
  // The EnabledEnum parser accepts a boolean first (on/off, true/false), then
  // the two named states.
  const enabledValues = ['on', 'off', ...(enumValuesByName.get('EnableRewriting') ?? [])];
  enumValuesByName.set('EnableRewriting', enabledValues);

  const resolveDefaultTok = (tok, src) => {
    let r = resolveDefault(tok, constants, ENUM_DEFAULTS);
    if (r.value === null && /^[a-z_]\w*$/.test(tok.trim())) {
      // A local variable (default_densities, kDefaultBeaconUrls is a struct):
      // follow its initializer to the constant.
      const init = localInitializer(src, tok.trim());
      if (init) r = resolveDefault(init, constants, ENUM_DEFAULTS);
    }
    if (r.value === null && /^k[A-Z]\w*s$/.test(tok.trim())) {
      const init = localInitializer(src, tok.trim());
      if (init) r = resolveDefault(init, constants, ENUM_DEFAULTS);
    }
    return r;
  };

  const registrations = [
    ...parsePropertiesInc(propertiesInc).map((r) => ({ ...r, src: propertiesInc })),
    ...parsePropertyCalls(rewriteOptionsCc, 'AddBaseProperty', 'rewrite_options').map((r) => ({
      ...r,
      src: rewriteOptionsCc,
    })),
    ...parsePropertyCalls(systemCc, 'AddSystemProperty', 'system', 'kServerScope').map((r) => ({
      ...r,
      src: systemCc,
    })),
    ...parsePropertyCalls(apacheCc, 'AddApacheProperty', 'apache', 'kServerScope').map((r) => ({
      ...r,
      src: apacheCc,
    })),
    ...parsePropertyCalls(ngxCc, 'add_ngx_option', 'nginx').map((r) => ({ ...r, src: ngxCc })),
  ];

  const byName = new Map();
  for (const r of registrations) {
    const name = resolveName(r.nameTok);
    if (!name || INTERNAL_OPTIONS.has(name)) continue;
    const scope = SCOPE_BY_TOKEN[r.scopeTok?.trim().replace(/^(?:\w+::)+/, '')] ?? null;
    if (!scope) warnings.push(`unresolved scope ${r.scopeTok} for ${name}`);
    const keywords = KEYWORD_LIST_DEFAULTS.has(name);
    const { value: def, type } = keywords
      ? { value: KEYWORD_LIST_DEFAULTS.get(name), type: 'keywords' }
      : resolveDefaultTok(r.defaultTok, r.src);
    if (def === null && !keywords) {
      warnings.push(`unresolved default for ${name}: ${r.defaultTok}`);
    }
    const unwritable = UNWRITABLE_DEFAULTS.get(name);
    if (unwritable && String(def) !== unwritable.registered) {
      warnings.push(`${name} is no longer registered with ${unwritable.registered}: ${def}`);
    }
    const help = normalizeHelp(r.help);
    // mod_instaweb.cc registers an Apache directive only for options that
    // carry help text; nginx accepts every registered option by name.
    const platforms =
      r.origin === 'apache'
        ? ['apache']
        : r.origin === 'nginx'
          ? ['nginx']
          : help === null
            ? ['nginx']
            : ['apache', 'nginx'];
    const enumValues = enumValuesByName.get(name) ?? null;
    const valueType = enumValues ? 'enum' : type;
    const entry = byName.get(name);
    if (entry) {
      // Same name registered by two ports (DaemonSocketPath and friends).
      for (const pf of platforms) if (!entry.platforms.includes(pf)) entry.platforms.push(pf);
      if (help && help !== entry.description) entry.descriptionByPlatform[r.origin] = help;
      continue;
    }
    byName.set(name, {
      name,
      kind: 'option',
      origin: r.origin,
      id:
        literalString(r.idTok) ??
        constants.get(r.idTok?.trim().replace(/^(?:\w+::)+/, ''))?.value ??
        null,
      scope,
      valueType,
      args: argsFor(valueType, enumValues),
      default: unwritable ? null : def,
      defaultNote: unwritable?.note,
      description: help,
      descriptionSource: help === null ? null : 'source',
      descriptionByPlatform: {},
      platforms,
      safeToPrint: r.safeToPrint,
      deprecated: /^Deprecated and ignored/i.test(help ?? ''),
    });
  }

  // Options a port still accepts but ignores (AddDeprecatedProperty).
  for (const d of [
    ...parseDeprecatedProperties(rewriteOptionsCc, 'rewrite_options'),
    ...parseDeprecatedProperties(apacheCc, 'apache'),
  ]) {
    if (!d.name || byName.has(d.name)) continue;
    byName.set(d.name, {
      name: d.name,
      kind: 'deprecated',
      origin: d.origin,
      id: null,
      scope: SCOPE_BY_TOKEN[d.scopeTok.trim().replace(/^(?:\w+::)+/, '')] ?? null,
      valueType: null,
      args: 'value',
      default: null,
      description:
        d.origin === 'apache'
          ? 'Removed option; the name is still accepted and ignored.'
          : 'Removed option. All three servers still accept the name and ignore it, with a warning that it has no effect; remove the line. It has no replacement.',
      descriptionSource: 'generator',
      descriptionByPlatform: {},
      platforms: d.origin === 'apache' ? ['apache'] : ['apache', 'nginx'],
      safeToPrint: null,
      deprecated: true,
    });
  }

  // Renamed options (kRenamedOptionNameData): the old name maps to the new one.
  const renamedBlock = /kRenamedOptionNameData\[\] = \{([\s\S]*?)\};/.exec(
    stripComments(rewriteOptionsCc),
  );
  const addRenamed = (oldName, newName, origin, platforms, scopeFallback) => {
    const target = byName.get(newName);
    byName.set(oldName, {
      name: oldName,
      kind: 'renamed',
      origin,
      id: null,
      scope: target?.scope ?? scopeFallback,
      valueType: null,
      args: target?.args ?? 'value',
      default: null,
      description: `Former name of ${newName}; accepted and mapped to it.`,
      descriptionSource: 'generator',
      descriptionByPlatform: {},
      platforms,
      safeToPrint: null,
      deprecated: true,
      renamedTo: newName,
    });
  };
  if (renamedBlock) {
    for (const m of renamedBlock[1].matchAll(/\{\s*"([^"]+)",\s*"([^"]+)"\s*\}/g)) {
      addRenamed(m[1], m[2], 'rewrite_options', ['apache', 'nginx'], 'directory');
    }
  }

  // Directives that are not registered options are handled by name in the
  // parsers. Which names the shared code handles decides whether a directive
  // from the Apache command table also exists on nginx.
  const handledShared = new Set();
  const collectHandled = (src, signatures, varName) => {
    const clean = stripComments(src);
    for (const sig of signatures) {
      const start = clean.indexOf(sig);
      if (start === -1) {
        warnings.push(`handler not found: ${sig}`);
        continue;
      }
      const body = clean.slice(start, clean.indexOf('\n}', start));
      for (const m of body.matchAll(
        new RegExp(`StringCaseEqual\\(${varName},\\s*((?:\\w+::)*k[A-Z]\\w*|"[^"]+")\\)`, 'g'),
      )) {
        const name = resolveName(m[1]);
        if (name) handledShared.add(name);
      }
      for (const m of body.matchAll(
        new RegExp(`StringCaseEqual\\(\\s*"([^"]+)",\\s*${varName}\\)`, 'g'),
      )) {
        handledShared.add(m[1]);
      }
    }
  };
  collectHandled(
    rewriteOptionsCc,
    [
      'RewriteOptions::ParseAndSetOptionFromNameWithScope(',
      'RewriteOptions::OptionSettingResult RewriteOptions::ParseAndSetOptionFromName2(',
      'RewriteOptions::OptionSettingResult RewriteOptions::ParseAndSetOptionFromName3(',
    ],
    'name',
  );
  collectHandled(systemCc, ['SystemRewriteOptions::ParseAndSetOptionFromName2('], 'name');
  collectHandled(
    factoryCc,
    [
      'SystemRewriteDriverFactory::ParseAndSetOption1(',
      'SystemRewriteDriverFactory::ParseAndSetOption2(',
    ],
    'option',
  );

  // From 2.10.0 the factory hands these names to SystemProcessOptions.
  if (processOptions) {
    for (const name of parseProcessOptionNames(processOptions.src)) handledShared.add(name);
  }

  // Process-level factory directives: the factory parser refuses (or warns
  // and ignores) them outside the top-level configuration.
  const factoryNames = new Set(
    [
      ...parseNamedStrings(factoryCc).values(),
      ...(processOptions ? parseNamedStrings(processOptions.src).values() : []),
    ].filter((v) => handledShared.has(v)),
  );
  requireEntries(
    [...factoryNames],
    processOptions?.rel ?? 'pagespeed/system/system_rewrite_driver_factory.cc',
    'process-scope directive names',
  );

  const tableProblems = [];
  const apacheCommands = parseApacheCommandTable(directiveTable.src, tableProblems);
  requireNoProblems(tableProblems, directiveTable.rel);
  requireEntries(apacheCommands, directiveTable.rel, 'Apache command-table entries');

  // GetOptionScope compares these lists case-insensitively (the list spells
  // FetcherTimeoutMs, the option is FetcherTimeOutMs).
  const lower = (names) => new Set(names.map((n) => n.toLowerCase()));
  const serverOnly = lower(parseStringArray(ngxCc, 'server_only_options'));
  const mainOnly = lower(parseStringArray(ngxCc, 'main_only_options'));
  const inList = (set, name) => set.has(name.toLowerCase());
  // IisRewriteOptions::GetOptionScope consults the same two kinds of list
  // (iis_rewrite_options.cpp) before the option's own scope.
  const iisServerOnly = lower(parseStringArray(iisCc, 'server_only_options'));
  const iisMainOnly = lower(parseStringArray(iisCc, 'main_only_options'));
  requireEntries(
    [...iisServerOnly],
    'pagespeed/iis/iis_rewrite_options.cpp',
    'IIS server_only_options',
  );
  // The one-word switches IIS reads: on, off and unplugged, but not standby.
  const iisWords = parseIisSingleWords(iisCc);
  requireEntries(iisWords, 'pagespeed/iis/iis_rewrite_options.cpp', 'IIS one-word switches');
  const nginxScopeFor = (name) =>
    inList(mainOnly, name) ? 'process' : inList(serverOnly, name) ? 'server' : 'directory';

  for (const cmd of apacheCommands) {
    const name = cmd.name;
    if (name === 'If') {
      byName.set('If', {
        name: 'If',
        kind: 'directive',
        origin: 'apache',
        id: null,
        scope: 'server',
        valueType: null,
        args: 'spdy|!spdy',
        apacheName: '<ModPagespeedIf',
        default: null,
        description: cmd.help,
        descriptionSource: 'source',
        descriptionByPlatform: {},
        platforms: ['apache'],
        safeToPrint: null,
        deprecated: true,
      });
      continue;
    }
    if (cmd.apacheName === 'ModPagespeed') {
      byName.set('ModPagespeed', {
        name: 'ModPagespeed',
        kind: 'directive',
        master: true,
        origin: 'rewrite_options',
        id: null,
        scope: 'directory',
        valueType: 'enum',
        args: (enabledValues ?? ['on', 'off']).join('|'),
        argsIis: enabledValues.filter((v) => iisWords.includes(v)).join('|'),
        default: null,
        description:
          'The module switch. on optimizes; standby serves already-optimized .pagespeed. resources and answers query-parameter requests but optimizes no new traffic; unplugged intercepts nothing (on nginx, off is an alias for unplugged). On nginx, pagespeed off; (or unplugged) also works in a location block. On Apache, unplugged takes full effect only in the server config or a virtual host; in a directory it is accepted but acts like off. nginx needs an explicit pagespeed on; in the server block. On IIS, set standby with `pagespeed EnableRewriting standby`.',
        descriptionSource: 'generator',
        descriptionByPlatform: {},
        platforms: ['apache', 'nginx'],
        safeToPrint: null,
        deprecated: false,
      });
      continue;
    }
    const existing = byName.get(name);
    if (existing) {
      // The static table makes an option an Apache directive even when its
      // registration carries no help text (FetcherTimeOutMs).
      if (!existing.platforms.includes('apache')) {
        existing.platforms.push('apache');
        existing.apacheScope = cmd.directoryOk ? 'directory' : 'server';
      }
      if (!existing.description && cmd.help && !isSyntaxHint(cmd.help)) {
        existing.description = cmd.help;
        existing.descriptionSource = 'source';
      }
      continue;
    }
    const renamed =
      /^DEPRECATED, use ModPagespeed(\w+)\.|^Deprecated\.\s+Use ModPagespeed(\w+)/i.exec(
        cmd.help ?? '',
      );
    if (renamed) {
      addRenamed(
        name,
        renamed[1] ?? renamed[2],
        'apache',
        ['apache'],
        cmd.directoryOk ? 'directory' : 'server',
      );
      continue;
    }
    const shared = handledShared.has(name);
    const factory = factoryNames.has(name);
    const platforms = shared || factory ? ['apache', 'nginx'] : ['apache'];
    const help = isSyntaxHint(cmd.help) ? null : cmd.help;
    byName.set(name, {
      name,
      kind: 'directive',
      origin: factory ? 'factory' : shared ? 'rewrite_options' : 'apache',
      id: null,
      scope: factory ? 'process' : cmd.directoryOk ? 'directory' : 'server',
      apacheScope:
        !factory && cmd.directoryOk && !cmd.htaccessOk ? 'directory-no-htaccess' : undefined,
      scopeNginx: factory ? 'process' : nginxScopeFor(name),
      valueType: null,
      args: DIRECTIVE_ARGS[name] ?? (cmd.arity === 1 ? 'value' : null),
      arity: cmd.arity,
      default: null,
      description: help,
      descriptionSource: help ? 'source' : null,
      descriptionByPlatform: {},
      platforms,
      safeToPrint: null,
      deprecated: false,
    });
    if (!(name in DIRECTIVE_ARGS)) warnings.push(`no argument shape for directive ${name}`);
  }

  for (const d of NGINX_ONLY_DIRECTIVES) {
    if (byName.has(d.name)) continue;
    byName.set(d.name, {
      name: d.name,
      kind: 'directive',
      origin: 'nginx',
      id: null,
      scope: d.scope,
      valueType: null,
      args: DIRECTIVE_ARGS[d.name] ?? 'value',
      default: null,
      description: d.description,
      descriptionSource: d.description ? 'generator' : null,
      descriptionByPlatform: {},
      platforms: ['nginx'],
      safeToPrint: null,
      deprecated: false,
    });
  }

  // IIS-only options and directives. A name no other port accepts is added;
  // a name that IisRewriteOptions registers and another port registers too
  // gets IIS marked on it. Options shared through RewriteOptions and
  // SystemRewriteOptions are marked further down.
  for (const r of parsePropertyCalls(iisCc, 'add_iis_option', 'iis')) {
    const name = resolveName(r.nameTok);
    if (!name) continue;
    const scope = SCOPE_BY_TOKEN[r.scopeTok?.trim().replace(/^(?:\w+::)+/, '')] ?? null;
    if (!scope) warnings.push(`unresolved scope ${r.scopeTok} for ${name}`);
    // A name another port also registers (AdminPath, StatisticsPath,
    // DaemonSocketPath ...) is the same directive: mark IIS on it, with the
    // scope IisRewriteOptions registers it under.
    const shared = byName.get(name);
    if (shared) {
      if (!shared.platforms.includes('iis')) shared.platforms.push('iis');
      shared.scopeIis = scope;
      const { value: iisDef } = resolveDefaultTok(r.defaultTok, iisCc);
      if (iisDef !== null && JSON.stringify(iisDef) !== JSON.stringify(shared.default)) {
        shared.defaultIis = iisDef;
      }
      continue;
    }
    const { value: def, type } = resolveDefaultTok(r.defaultTok, iisCc);
    if (def === null) warnings.push(`unresolved default for ${name}: ${r.defaultTok}`);
    const help = normalizeHelp(r.help);
    byName.set(name, {
      name,
      kind: 'option',
      origin: 'iis',
      id: literalString(r.idTok),
      scope,
      valueType: type,
      args: argsFor(type, null),
      default: def,
      description: help,
      descriptionSource: help === null ? null : 'source',
      descriptionByPlatform: {},
      platforms: ['iis'],
      safeToPrint: r.safeToPrint,
      deprecated: false,
    });
  }
  const iisClean = stripComments(iisCc);
  const iisHandled = parseIisHandledDirectives(iisCc);
  for (const name of IIS_HANDLED_SHARED) {
    const shared = byName.get(name);
    if (!iisHandled.includes(name) || !shared) {
      warnings.push(`IIS directive ${name} is no longer handled in iis_rewrite_options.cpp`);
      continue;
    }
    if (!shared.platforms.includes('iis')) shared.platforms.push('iis');
  }
  const iisKnown = new Set([
    ...IIS_HANDLED_SHARED,
    ...IIS_HANDLED_NO_EFFECT,
    ...IIS_ONLY_DIRECTIVES.map((d) => d.name),
  ]);
  for (const name of iisHandled) {
    if (!iisKnown.has(name)) warnings.push(`IIS handles directive ${name} by name; classify it`);
  }
  for (const word of iisWords) {
    if (!enabledValues.includes(word) && !iisKnown.has(word)) {
      warnings.push(`IIS handles the single word ${word}; classify it`);
    }
  }
  for (const d of IIS_ONLY_DIRECTIVES) {
    if (byName.has(d.name)) continue;
    if (!iisClean.includes(d.test ?? `IsDirective(directive, "${d.name}")`)) {
      warnings.push(`IIS directive ${d.name} is no longer handled in iis_rewrite_options.cpp`);
      continue;
    }
    const globalSrc = d.globalFile ? stripComments(p(d.globalFile)) : iisClean;
    const init = d.noValue
      ? null
      : new RegExp(`\\bbool ${d.global}\\s*=\\s*(true|false);`).exec(globalSrc);
    if (!init && !d.noValue) warnings.push(`unresolved default for ${d.name}: ${d.global}`);
    byName.set(d.name, {
      name: d.name,
      kind: 'directive',
      origin: 'iis',
      id: null,
      scope: d.scope,
      valueType: d.noValue ? null : 'bool',
      args: d.noValue ? '' : 'on|off',
      default: init ? (init[1] === 'true' ? 'on' : 'off') : null,
      description: d.description,
      descriptionSource: 'generator',
      descriptionByPlatform: {},
      platforms: ['iis'],
      contextIis: d.contextIis,
      safeToPrint: null,
      deprecated: false,
    });
  }

  // The registered default of RewriteLevel is the base class's PassThrough,
  // but neither server runs with it: Apache's create_dir_config calls
  // SetDefaultRewriteLevel and nginx's NewRewriteOptions calls SetRewriteLevel
  // on every new configuration. The effective default is what both set; when
  // the two ports disagree, or the call is gone, the registered value stays
  // and the run warns.
  const rewriteLevel = byName.get('RewriteLevel');
  if (rewriteLevel) {
    const ngxFactoryCc = p('pagespeed/nginx/ngx_rewrite_driver_factory.cc');
    const apacheLevel =
      /SetDefaultRewriteLevel\(\s*RewriteOptions::(k\w+)\s*\)/.exec(modInstawebCc)?.[1] ?? null;
    // The body of NgxRewriteDriverFactory::NewRewriteOptions, or null when
    // the definition or its closing brace is not found.
    const ngxStart = ngxFactoryCc.indexOf('NgxRewriteDriverFactory::NewRewriteOptions()');
    const ngxEnd = ngxStart === -1 ? -1 : ngxFactoryCc.indexOf('\n}', ngxStart);
    const ngxBody = ngxEnd === -1 ? null : ngxFactoryCc.slice(ngxStart, ngxEnd);
    const ngxLevel =
      ngxBody === null
        ? null
        : (/SetRewriteLevel\(\s*RewriteOptions::(k\w+)\s*\)/.exec(ngxBody)?.[1] ?? null);
    const portDefault =
      apacheLevel && apacheLevel === ngxLevel ? ENUM_DEFAULTS.get(apacheLevel) : null;
    if (portDefault) rewriteLevel.default = portDefault;
    else
      warnings.push(
        `RewriteLevel: no common port default (Apache ${apacheLevel}, nginx ${ngxLevel}); kept ${rewriteLevel.default}`,
      );
  }

  // Process-level directives: the default is the factory member's
  // initializer, with the Apache and IIS factories' own values where they
  // differ (see FACTORY_DEFAULTS).
  const apacheFactoryCc = pIfPresent('pagespeed/apache/apache_rewrite_driver_factory.cc');
  const iisSettingsH = pIfPresent(IIS_SETTINGS_H);
  for (const fd of FACTORY_DEFAULTS) {
    const d = byName.get(fd.name);
    if (!d) continue;
    const src = pIfPresent(fd.file);
    const init = src ? memberInitializer(src.src, fd.member) : null;
    const def = init === null ? null : factoryInitValue(init, fd.zero);
    if (def === null) {
      warnings.push(`unresolved default for ${fd.name}: ${fd.file} ${fd.member}`);
      continue;
    }
    d.default = def;
    if (fd.apache && d.platforms.includes('apache') && apacheFactoryCc) {
      const call = new RegExp(`\\b${fd.apache}\\((true|false)\\);`).exec(
        stripComments(apacheFactoryCc.src),
      );
      const apacheDef = call ? factoryInitValue(call[1]) : null;
      if (apacheDef !== null && apacheDef !== def) d.defaultApache = apacheDef;
    }
    if (fd.iis && iisSettingsH) {
      const iisInit = memberInitializer(iisSettingsH.src, fd.iis);
      const iisDef = iisInit === null ? null : factoryInitValue(iisInit, fd.zero);
      if (iisDef === null) warnings.push(`unresolved IIS default for ${fd.name}: ${fd.iis}`);
      else if (iisDef !== def) d.defaultIis = iisDef;
    }
  }

  // IIS reads its configuration through IisRewriteOptions, a
  // SystemRewriteOptions subclass, and passes every directive it does not
  // handle itself to ParseAndSetOptionFromName{1,2,3}
  // (pagespeed/iis/iis_rewrite_options.cpp). So every option and shared
  // directive that RewriteOptions or SystemRewriteOptions registers works on
  // IIS as well. Factory-level and port-specific names do not.
  for (const d of byName.values()) {
    if (
      (d.kind === 'option' || d.kind === 'directive') &&
      (d.origin === 'rewrite_options' || d.origin === 'system') &&
      !d.platforms.includes('iis')
    ) {
      d.platforms.push('iis');
    }
  }

  // Prose from the docs overlay fills in where the source has only a syntax
  // hint or nothing at all.
  for (const d of byName.values()) {
    const prose = overlay[d.name];
    if (prose && (d.description === null || d.kind === 'directive')) {
      d.description = prose;
      d.descriptionSource = 'docs';
    }
  }
  applyHelpCorrections(byName, loadOverlay('directives-overlay.json', 'corrections'));

  const directives = [...byName.values()]
    .map((d) => {
      const base = CONTEXT_BY_SCOPE[d.scope] ?? { apache: null, nginx: null, query: false };
      const apacheScope = APACHE_IGNORED_IN_HTACCESS.has(d.name)
        ? 'directory-no-htaccess'
        : (d.apacheScope ?? d.scope);
      // NgxRewriteOptions::GetOptionScope consults its server-only and
      // main-only name lists before the option's own scope.
      const nginxScope =
        d.scopeNginx ??
        (inList(mainOnly, d.name)
          ? 'process'
          : inList(serverOnly, d.name) || NGINX_SERVER_CONFIG_ONLY.has(d.name)
            ? 'server'
            : d.scope);
      const context = {
        apache: d.platforms.includes('apache')
          ? (CONTEXT_BY_SCOPE[apacheScope]?.apache ?? null)
          : null,
        nginx: d.platforms.includes('nginx') ? (CONTEXT_BY_SCOPE[nginxScope]?.nginx ?? null) : null,
        query: base.query,
      };
      if (d.platforms.includes('iis')) {
        const iisScope = inList(iisMainOnly, d.name)
          ? 'process'
          : inList(iisServerOnly, d.name) || IIS_SITE_CONFIG_ONLY.has(d.name)
            ? 'server'
            : (d.scopeIis ?? d.scope);
        context.iis = d.contextIis ?? IIS_CONTEXT_BY_SCOPE[iisScope] ?? null;
      }
      const syntax = syntaxFor(d.name, d.args, d.platforms, d.master === true, d.argsIis);
      if (d.apacheName) syntax.apache = `${d.apacheName} ${d.args}>`;
      return {
        name: d.name,
        kind: d.kind,
        area: classify(d),
        platforms: [...d.platforms].sort(),
        syntax,
        default: d.default,
        defaultNote: d.defaultNote,
        defaultApache: d.defaultApache,
        defaultIis: d.defaultIis,
        context,
        since: null,
        description: d.description,
        descriptionSource: d.descriptionSource,
        descriptionByPlatform: Object.keys(d.descriptionByPlatform).length
          ? d.descriptionByPlatform
          : undefined,
        scope: d.scope,
        scopeNginx: d.scopeNginx,
        valueType: d.valueType,
        id: d.id,
        origin: d.origin,
        deprecated: d.deprecated,
        renamedTo: d.renamedTo,
        safeToPrint: d.safeToPrint,
      };
    })
    .sort((a, b) => a.name.localeCompare(b.name, 'en'));

  return { directives, enumValues: Object.fromEntries(enumValuesByName) };
}

// ---------------------------------------------------------------------------
// Filters
// ---------------------------------------------------------------------------

const CANONICAL_SPELLING = ['trim_urls', 'insert_image_dimensions'];

export function buildFilters(moduleSrc, warnings) {
  const p = (rel) => read(join(moduleSrc, rel));
  const rewriteOptionsCc = p('net/instaweb/rewriter/rewrite_options.cc');
  const rewriteOptionsH = p('net/instaweb/rewriter/public/rewrite_options.h');
  const gperf = p('net/instaweb/rewriter/rewrite_filter_names.gperf');
  const constants = parseConstants([rewriteOptionsCc, rewriteOptionsH]);

  const names = parseFilterNames(gperf);
  const vector = new Map(parseFilterVector(rewriteOptionsCc).map((v) => [v.enumTok, v]));
  const sets = {
    core: new Set(parseFilterSet(rewriteOptionsCc, 'kCoreFilterSet')),
    optimizeForBandwidth: new Set(
      parseFilterSet(rewriteOptionsCc, 'kOptimizeForBandwidthFilterSet'),
    ),
    dangerous: new Set(parseFilterSet(rewriteOptionsCc, 'kDangerousFilterSet')),
  };
  const aliasesRaw = parseFilterAliases(rewriteOptionsCc);
  // Filters the module itself lists as deprecated no-ops (kDeprecatedFilterNotes).
  const deprecatedList = parseDeprecatedFilterNotes(rewriteOptionsCc);
  if (deprecatedList.length === 0)
    warnings.push('kDeprecatedFilterNotes not found in rewrite_options.cc');
  const deprecatedNotes = new Set(deprecatedList);
  const overlay = loadOverlay('filters-overlay.json', 'filters');
  const examples = parseExamples(read(resolve(WEBSITE_ROOT, 'src/data/examples.ts')));

  // Alternate spellings: two gperf names for one enum.
  const namesByEnum = new Map();
  for (const n of names) {
    const list = namesByEnum.get(n.enumTok) ?? [];
    list.push(n.name);
    namesByEnum.set(n.enumTok, list);
  }
  const canonicalFor = (enumTok) => {
    const list = namesByEnum.get(enumTok) ?? [];
    return list.find((n) => CANONICAL_SPELLING.includes(n)) ?? list[0] ?? null;
  };

  const idOf = (tok) => {
    if (!tok) return null;
    const lit = literalString(tok);
    if (lit !== null) return lit;
    const c = constants.get(tok.replace(/^(?:\w+::)+/, ''));
    return c?.kind === 'string' ? c.value : null;
  };

  const filters = names.map((n) => {
    const v = vector.get(n.enumTok);
    if (!v)
      warnings.push(`filter ${n.name} (${n.enumTok}) has no kFilterVectorStaticInitializer entry`);
    const canonical = canonicalFor(n.enumTok);
    const o = overlay[n.name] ?? {};
    if (!o.category) warnings.push(`filters-overlay.json has no category for ${n.name}`);
    const dangerous = sets.dangerous.has(n.enumTok);
    const deprecated =
      /Deprecated$/.test(n.enumTok) || v?.label === 'Deprecated.' || deprecatedNotes.has(n.enumTok);
    return {
      name: n.name,
      enum: n.enumTok,
      id: idOf(v?.idTok),
      label: v?.label ?? null,
      core: sets.core.has(n.enumTok),
      optimizeForBandwidth: sets.optimizeForBandwidth.has(n.enumTok),
      dangerous,
      deprecated,
      alternateSpellingOf: canonical !== n.name ? canonical : null,
      category: o.category ?? null,
      summary: o.summary ?? null,
      risk: dangerous ? 'Dangerous' : deprecated ? 'Deprecated' : (o.risk ?? null),
      riskSource: dangerous || deprecated ? 'source' : o.risk ? 'docs' : null,
      note: o.note ?? null,
      example: examples.get(n.name) ?? null,
    };
  });

  const membership = (enumToks, set) => {
    const inSet = enumToks.filter((e) => set.has(e)).length;
    return inSet === enumToks.length ? true : inSet === 0 ? false : 'partial';
  };
  const aliases = [];
  const setKeywords = {};
  for (const [name, a] of Object.entries(aliasesRaw)) {
    if (a.members.length === 0) {
      setKeywords[name] = a.sets.map((s) =>
        s.replace(/^k|FilterSet$/g, '').replace(/^./, (c) => c.toLowerCase()),
      );
      continue;
    }
    const o = overlay[name] ?? {};
    if (!o.category) warnings.push(`filters-overlay.json has no category for alias ${name}`);
    aliases.push({
      name,
      members: a.members.map(canonicalFor),
      core: membership(a.members, sets.core),
      optimizeForBandwidth: membership(a.members, sets.optimizeForBandwidth),
      category: o.category ?? null,
      summary: o.summary ?? null,
      risk: o.risk ?? null,
      riskSource: o.risk ? 'docs' : null,
      note: o.note ?? null,
      example: examples.get(name) ?? null,
    });
  }

  const toNames = (set) =>
    [...set]
      .map(canonicalFor)
      .filter(Boolean)
      .sort((a, b) => a.localeCompare(b, 'en'));
  return {
    filters: filters.sort((a, b) => a.name.localeCompare(b.name, 'en')),
    aliases: aliases.sort((a, b) => a.name.localeCompare(b.name, 'en')),
    sets: {
      core: toNames(sets.core),
      optimizeForBandwidth: toNames(sets.optimizeForBandwidth),
      dangerous: toNames(sets.dangerous),
    },
    setKeywords,
  };
}

/** slug + filters of every example in examples.ts, as Map<filterName, examplePath>. */
export function parseExamples(examplesTs) {
  const direct = new Map();
  const primary = new Map();
  const re = /slug:\s*'([^']+)'[\s\S]*?filters:\s*'([^']+)'/g;
  let m;
  while ((m = re.exec(examplesTs)) !== null) {
    const slug = m[1];
    const filters = m[2].split(',').map((f) => f.trim().replace(/^[+-]/, ''));
    if (filters.includes(slug)) direct.set(slug, `/examples/${slug}/`);
    if (!primary.has(filters[0])) primary.set(filters[0], `/examples/${slug}/`);
  }
  const out = new Map(primary);
  for (const [k, v] of direct) out.set(k, v);
  return out;
}

// ---------------------------------------------------------------------------
// Main
// ---------------------------------------------------------------------------

export function generate({ moduleSrc, tag }) {
  const warnings = [];
  const git = gitInfo(moduleSrc);
  const pinTag = tag ?? git.tag;
  if (!pinTag) {
    throw new Error('cannot determine the mod_pagespeed tag: pass --tag or check out a tag');
  }
  const moduleSource = { repo: MODULE_REPO_URL, tag: pinTag, commit: git.commit };
  const treeSource = (path) => ({ repo: THIS_REPO_URL, path });

  const { directives, enumValues } = buildModuleDirectives(moduleSrc, warnings);
  const filters = buildFilters(moduleSrc, warnings);
  const workerFlags = parseWorkerUsage(read(resolve(REPO_ROOT, 'src/worker/main.cc')));
  const configKeys = parseConfigKeys(
    read(resolve(REPO_ROOT, 'src/worker/config_file.cc')),
    read(resolve(REPO_ROOT, 'src/worker/worker.h')),
  );
  const thin = parseThinModuleDirectives(
    read(resolve(REPO_ROOT, 'src/nginx/ngx_pagespeed_module.cc')),
  );

  const generator = 'website/scripts/generate-references.mjs';
  const files = {
    'source-pin.json': { mod_pagespeed: pinTag },
    'module-directives.json': {
      source: moduleSource,
      generator,
      areas: AREA_ORDER,
      enumValues,
      directives,
    },
    'worker-flags.json': {
      source: treeSource('src/worker/main.cc'),
      generator,
      flags: workerFlags,
    },
    'config-keys.json': {
      source: treeSource('src/worker/config_file.cc'),
      generator,
      keys: configKeys,
    },
    'thin-module-directives.json': {
      source: treeSource('src/nginx/ngx_pagespeed_module.cc'),
      generator,
      directives: thin,
    },
    'filters.json': { source: moduleSource, generator, ...filters },
  };
  return { files, warnings };
}

/**
 * Throws when a registration source yields nothing: the module moved its
 * registrations to a layout the parsers do not read, and the reference would
 * silently lose every entry that file used to provide.
 */
export function requireEntries(entries, file, what) {
  if (entries.length > 0) return;
  throw new Error(
    `no ${what} parsed from ${file}: the module source layout changed; ` +
      'teach scripts/lib/reference-parsers.mjs to read it',
  );
}

/**
 * Throws when a registration table had rows the parser could not read (an
 * unknown kind or a name that does not resolve): each one would otherwise drop
 * a directive from the reference without a word.
 */
export function requireNoProblems(problems, file) {
  if (problems.length === 0) return;
  throw new Error(
    `${problems.length} unreadable row(s) in ${file}: ${problems.join('; ')}; ` +
      'teach scripts/lib/reference-parsers.mjs to read them',
  );
}

/** Generating fewer than this share of the committed directives is refused. */
export const MIN_DIRECTIVE_SHARE = 0.9;

/**
 * Throws when a generation yields sharply fewer module directives than the
 * committed reference. `committed` is null when there is no committed file.
 */
export function checkDirectiveCount(generated, committed) {
  if (committed === null || committed === undefined) return;
  if (generated >= committed * MIN_DIRECTIVE_SHARE) return;
  throw new Error(
    `generated ${generated} module directives, the committed reference has ${committed}: ` +
      'a drop this large means registrations moved to a source file the generator does not ' +
      'read (see the file list at the top of scripts/generate-references.mjs). ' +
      'If the drop is real, rerun with --allow-shrink.',
  );
}

export function serialize(obj) {
  return `${JSON.stringify(obj, null, 2)}\n`;
}

function main(argv) {
  const args = new Map();
  for (let i = 0; i < argv.length; i++) {
    if (argv[i].startsWith('--')) {
      const next = argv[i + 1];
      if (next && !next.startsWith('--')) {
        args.set(argv[i], next);
        i++;
      } else args.set(argv[i], true);
    }
  }
  const moduleSrc = args.get('--module-src');
  if (typeof moduleSrc !== 'string') {
    console.error(
      'usage: generate-references.mjs --module-src DIR [--out DIR] [--tag vX.Y.Z] [--check] [--allow-shrink]',
    );
    process.exit(2);
  }
  const outDir = resolve(typeof args.get('--out') === 'string' ? args.get('--out') : REFERENCE_DIR);
  // Every guard reports the same way: one `error:` line and exit 1.
  let generated;
  try {
    generated = generate({
      moduleSrc: resolve(moduleSrc),
      tag: typeof args.get('--tag') === 'string' ? args.get('--tag') : undefined,
    });
  } catch (e) {
    console.error(`error: ${e.message}`);
    process.exit(1);
  }
  const { files, warnings } = generated;
  for (const w of warnings) console.error(`warning: ${w}`);

  if (!args.get('--allow-shrink')) {
    const committedPath = join(REFERENCE_DIR, 'module-directives.json');
    if (!existsSync(committedPath)) {
      console.error(`warning: no committed ${committedPath}; the directive count is not checked`);
    }
    const committed = existsSync(committedPath)
      ? JSON.parse(read(committedPath)).directives.length
      : null;
    try {
      checkDirectiveCount(files['module-directives.json'].directives.length, committed);
    } catch (e) {
      console.error(`error: ${e.message}`);
      process.exit(1);
    }
  }

  if (args.get('--check')) {
    let stale = 0;
    for (const [name, obj] of Object.entries(files)) {
      const path = join(outDir, name);
      if (!existsSync(path) || read(path) !== serialize(obj)) {
        console.error(`stale: ${name}`);
        stale++;
      }
    }
    if (stale) process.exit(1);
    console.log('reference data is current');
    return;
  }

  mkdirSync(outDir, { recursive: true });
  for (const [name, obj] of Object.entries(files))
    writeFileSync(join(outDir, name), serialize(obj));
  const counts = {
    directives: files['module-directives.json'].directives.length,
    workerFlags: files['worker-flags.json'].flags.length,
    configKeys: files['config-keys.json'].keys.length,
    thinDirectives: files['thin-module-directives.json'].directives.length,
    filters: files['filters.json'].filters.length,
    aliases: files['filters.json'].aliases.length,
  };
  console.log(`wrote ${Object.keys(files).length} files to ${outDir}: ${JSON.stringify(counts)}`);
}

if (process.argv[1] && resolve(process.argv[1]) === fileURLToPath(import.meta.url)) {
  main(process.argv.slice(2));
}
