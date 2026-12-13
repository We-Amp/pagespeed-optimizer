# Base Library

Foundational utilities shared across all components.

## Key Files
- `string_util.h` -- string helpers not in `std::` or `absl::` (keep minimal)
- `message_handler.h` -- `MessageHandler` abstract base, `NullMessageHandler`, `ConsoleMessageHandler`
- `json_message_handler.h` -- `JsonMessageHandler`: captures messages as JSON (for worker API)
- `tee_message_handler.h` -- `TeeMessageHandler`: forwards to multiple handlers
- `writer.h` -- `Writer` abstract base (`net_instaweb::` namespace)
- `string_writer.h` -- `StringWriter`: writes to `std::string`
- `null_writer.h` -- `NullWriter`: discards output
- `url_util.h` -- URL parsing and resolution as browsers do it (`ResolveUrl`,
  `UrlHostname`, `UrlOrigin`), on the ada WHATWG URL parser (`@ada`): use it
  for any URL read from a page or stylesheet rather than parsing one by hand.
  Cache-key rules (not a browser's) stay in `lib/classify/url_normalizer.h`.
  ada internals used outside its public API (check them on every ada bump):
  `ada::unicode::percent_encode(std::string_view, const uint8_t[])` and
  `ada::character_sets::SPECIAL_QUERY_PERCENT_ENCODE`, both in
  `url_util.cc` (`PercentEncodeNonAscii`, `PercentEncodeQuery`). Everything
  else is the public API: `ada::parse<ada::url_aggregator>`, its getters and
  `get_components()`, and `ada::scheme::type`. ada documents that its input
  must be valid UTF-8; the worker hands it arbitrary bytes from pages and
  stylesheets, so that safety rests on fuzzing (`//lib/base:url_util_fuzz`
  here and ada's own OSS-Fuzz targets): on a bump, run the fuzz target and
  read ada's changelog for parser changes.
- `symbol_table.h` -- `SymbolTable`: interned string storage (used by HTML parser)
- `arena.h` -- arena allocator for HTML parser nodes
- `basictypes.h` -- `DISALLOW_COPY_AND_ASSIGN` macro (legacy)
- `printf_format.h` -- printf format attribute macros

## Namespaces
- `pagespeed::` -- `MessageHandler`, `MessageType`, `LogLevel`, string utilities
- `net_instaweb::` -- `Writer`, `StringWriter`, `NullWriter` (legacy)

## Testing
```bash
bazel test //test/lib/base/...
```

## Gotchas
- `Writer` is in `net_instaweb::` namespace (legacy), while `MessageHandler` is in `pagespeed::`.
- Only add to `string_util.h` if the functionality isn't available in `std::` or `absl::`.
