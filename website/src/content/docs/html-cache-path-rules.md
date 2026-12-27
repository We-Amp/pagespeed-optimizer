---
title: 'HTML cache rules per path'
description: 'DaemonHtmlCachePolicy: keep paths out of the HTML cache, or set who is answered, the grace window and a default lifetime for each path.'
order: 60.6
group: 'Agents'
menu: true
lastUpdated: 2026-12-27
datePublished: 2026-12-26
---

With `DaemonHtmlCachePolicy` you treat parts of a site differently in the
[HTML cache](/docs/html-cache/): keep the cart and the account pages out, or
give the blog other settings than the rest. It works on Apache, nginx and IIS.

> **Experimental.** The HTML cache and its settings can change between releases.

## Write a rule

A rule has a path pattern and one or more keys, separated by commas without
spaces.

```apache
ModPagespeedDaemonHtmlCachePolicy /cart* off
ModPagespeedDaemonHtmlCachePolicy /account* off
ModPagespeedDaemonHtmlCachePolicy /blog/* scope=all,grace=600
ModPagespeedDaemonHtmlCachePolicy /docs/* default-max-age=600
```

```nginx
pagespeed DaemonHtmlCachePolicy /cart* off;
pagespeed DaemonHtmlCachePolicy /account* off;
pagespeed DaemonHtmlCachePolicy /blog/* scope=all,grace=600;
pagespeed DaemonHtmlCachePolicy /docs/* default-max-age=600;
```

Use `scope=all` and `default-max-age=` only on paths where every anonymous visitor
gets the same page. A page that depends on the visitor's IP address, or on a login that
a proxy in front handles, does not belong there; see
[Other visitors on some paths](#other-visitors-on-some-paths).

On IIS, write `pagespeed DaemonHtmlCachePolicy /cart* off` in the site's
configuration file.

| Key | Effect on the matching paths |
| --- | --- |
| `off` | Pages are neither stored nor answered from the cache. Cannot be combined with another key. |
| `scope=agents` or `scope=all` | Who gets the stored HTML page. Replaces `DaemonHtmlCacheServeScope`. The Markdown copy goes to every client that prefers Markdown, in both scopes. |
| `grace=N` | The [grace window](/docs/html-cache/#the-grace-window) in seconds, 0 to 86400. Replaces `DaemonHtmlCacheGrace`. |
| `default-max-age=N` | The lifetime in seconds, 0 to 86400, for pages that arrive without any caching header. Replaces `DaemonHtmlCacheAgentDefaultMaxAge`. |

A key that a rule does not set keeps the value of the virtual host. A rule never
turns the HTML cache on. In `report-only`, only `off` has an effect: its pages are
counted as refused.

### Patterns

- A pattern starts with `/`, or is `*` for every path.
- `*` matches any characters, also `/`. So `/cart*` matches `/cartography` too;
  write `/cart/*` for only the pages under `/cart/`.
- `/account/*` does not match `/account` itself. To keep out both, write
  `/account*`, or add a second rule for `/account`.
- The query string is not part of the match, and ASCII letters match in upper and
  lower case.
- `%`, `?`, `#`, spaces and characters outside ASCII are not allowed in a
  pattern.
- The limits are 8 `*` and 512 bytes per pattern, and 64 rules per server or
  virtual host.

**The first rule that matches decides**, so put the exceptions first.

### Where rules go

Put rules at server or virtual host level: not in `.htaccess`, `<Directory>`,
`<Location>` or an nginx `location`.

A virtual host with rules of its own does not use the rules of the server
configuration. Repeat the `off` rules there that you still need. The server logs a
warning at startup when a virtual host drops them.

## Check a rule before you use it

On Apache and nginx, [`pagespeed-doctor`](/docs/pagespeed-doctor/) shows which rule
applies to a path, for each virtual host, and the settings that result:

```bash
sudo pagespeed-doctor --html-cache-path /blog/hello
```

**A line with an unknown key, a bad pattern or a 65th rule is refused:**

- On Apache and nginx, the server's config test fails, and the server does not
  start with that line. So run `apachectl configtest` or `nginx -t` before you
  restart.
- On IIS, the site keeps running, but its HTML cache stores and serves nothing
  until you correct the line and restart. The log names the line and the reason.

## Keep paths out

Use `off` for pages that must not be stored. For private pages, also let your
application send `Cache-Control: private` or `no-store`: such a page is never
stored, whatever the rules say.

- End the pattern with `*`. An address can carry parameters after a `;`, such as
  `/cart;jsessionid=1`, and `/cart` does not match that; `/cart*` does.
- A page on a path with a `;` or a `\` is never stored or answered from the
  cache, and only `off` rules are read there. To protect a page, always use `off`,
  not `scope=agents`, a short `grace=` or `default-max-age=0`.
- A page that was stored before you added the rule is not answered any more. It is
  removed at the next `GET` without any cookie, login or conditional header. On
  pages where visitors always have a cookie, that may not happen before the page
  expires. If you may remove the rule later, [purge](/docs/html-cache/#purging)
  those paths now: a page that is still stored and not expired is answered again
  when the rule is gone.

As soon as you have one rule, requests with `%`, `//`, or a `.` or `..` segment
in the path are not stored or answered from the cache, because a rule cannot be
matched reliably on them. Your server answers them as usual.

## Give pages without caching headers a lifetime

`default-max-age=N` stores pages whose origin sends no caching header at all. The
[conditions](/docs/html-cache/#pages-without-caching-headers) are those of
`DaemonHtmlCacheAgentDefaultMaxAge`, except that the scope of the virtual host
does not matter. `DaemonHtmlCacheMaxAge` limits the value.

Such pages are answered to any client that asks for Markdown and, with
`serve-cached-html` on Apache and nginx, also to AI agents. When the same rule says
`scope=all`, `serve-cached-html` gives them to every visitor, except on a request
with a cookie that is not [ignored](#ignored-cookies).

> **Use it only where every anonymous visitor gets the same page.** If a page
> differs by client IP address, country or region, `Accept-Language`, or a
> server-side A/B test, without a `Vary` naming it or a cookie that sets it apart,
> everyone gets the copy made for the first visitor. Give such pages
> `Cache-Control: private` or `no-store`.

- `default-max-age=0` means no default lifetime on these paths. It does not stop
  pages that the origin gives a lifetime; use `off` for that.
- These pages get no grace window, unless the rule has `grace=N` or you have set
  `DaemonHtmlCacheGrace` (not with `scope=all`; see below).
- When you change the value or remove the rule, the pages stored through it are
  not answered until they are stored again.

## Other visitors on some paths

`scope=all` answers every visitor from the stored page, on these paths only,
except on a request with a cookie that is not [ignored](#ignored-cookies). It works
in the mode `serve-cached-html`, on Apache and nginx.

> **Use it only where every anonymous visitor gets the same page.** The cache knows a
> visitor only by cookies, the `Authorization` header and a TLS client certificate. If your site recognizes
> visitors in another way, such as by IP address, or by a login that a proxy in front
> handles, everyone gets the page made for the first visitor.

On a virtual host with the scope `agents`, a `scope=all` rule does not take over
your `DaemonHtmlCacheGrace`. Its pages have no grace window unless the rule has
`grace=N`.

Changing `scope=` or `grace=` does not empty the cache.

### Ignored cookies

A request may carry the built-in analytics cookies, and the cookies you list in
`DaemonHtmlCacheIgnoreCookie`.
Never list a cookie that your site uses to recognize a visitor, such as a login or
"remember me" cookie: the page made for one visitor can then go to others. The server
recognizes only well-known session names and does not let you turn those off. It
cannot know the names your own site uses.
Apache and nginx refuse most well-known names as a configuration error; for the others
the line has no effect. On IIS, after a refused name the
HTML cache of the site stores and serves nothing. Any other cookie sends the request to your server.
The cookie of an [A/B experiment](/docs/experiments/#html-cache) is one of those: the
guide says when to list it.
There is one exception: with `DaemonHtmlCacheCredentialed explicit-public`, a page
that the origin marks `public` or gives an `s-maxage` can also be answered to a
visitor with other cookies. Such a page is also stored when a visitor with other
cookies asks for it, and then goes to everyone. Use `explicit-public` only if your site
never marks a personal page `public`. That exception does not apply to pages stored through
`default-max-age=`.

## See which rule matched

- **Access log.** On Apache, use `%{pagespeed-html-cache-rule}n` in a
  `LogFormat`. On nginx, use the variable `$pagespeed_html_cache_rule`. The value
  is the position of the rule, counted from 0, and a short id that stays the same
  when you move the rule.
- **Statistics.** `daemon_html_refused_rule_off` counts pages that a rule kept
  out of the store, `daemon_html_fallthrough_rule_off` requests that a rule sent
  to your server, and `daemon_html_removed_rule_off` stored pages that a rule
  removed. `daemon_html_refused_rule_noncanonical` and
  `daemon_html_fallthrough_rule_noncanonical` count the paths with `%`, `//` or
  dot segments.

## Next steps

- [HTML cache for AI agents](/docs/html-cache/) explains what is stored and how
  to turn it on.
- [The reference entry](/docs/configuration/#daemonhtmlcachepolicy) has the
  syntax and context of the directive.
