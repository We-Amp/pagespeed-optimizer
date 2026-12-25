---
title: 'Run an A/B experiment'
description: 'Give groups of visitors different mod_pagespeed settings: set up a control and a test group, join a group yourself, read the results, end the experiment.'
order: 42
group: 'Filters'
menu: true
lastUpdated: 2026-12-26
datePublished: 2026-12-26
---

In an experiment, mod_pagespeed divides your visitors into groups and gives each
group its own filters and settings. A cookie keeps a visitor in the same group.
You compare the groups in your own logs or analytics: mod_pagespeed does not
compare them for you.

It works on Apache, nginx and IIS.

## When an experiment is useful

Use one when only real visitors can answer the question:

- Does mod_pagespeed make this site faster for its visitors, and by how much?
- Does a filter outside the default set, such as
  [`defer_javascript`](/docs/javascript-filters/#defer_javascript), help here or
  does it hurt?
- Is a lower image quality acceptable, or does it cost orders?

You do not need one to see whether a filter breaks a page:
[join the group yourself](#join-a-group), or try the filter on a test server. On a
site with few visitors, the difference between two groups is mostly chance.

## Set up the groups

Each `ExperimentSpec` line defines one group. Always make one of them the control
group, with the settings you have now, and compare the others with it. Do not
compare with the visitors outside the experiment: their pages normally send no
[load time reports](#read-the-results).

Set experiments in the server's own configuration: the `server` block on nginx, the
`VirtualHost` on Apache, `pagespeed.config` on IIS. Keep all lines of an experiment
in one place, and use the same lines on every server behind a load balancer.

### Test one change

Here, 10% of the visitors are the control group and 10% also get
`defer_javascript`. The other 80% are outside the experiment and notice nothing.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RunExperiment on;
pagespeed ExperimentSpec "id=11;percent=10;default";
pagespeed ExperimentSpec "id=12;percent=10;default;enabled=defer_javascript";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRunExperiment on
ModPagespeedExperimentSpec "id=11;percent=10;default"
ModPagespeedExperimentSpec "id=12;percent=10;default;enabled=defer_javascript"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RunExperiment on
pagespeed ExperimentSpec "id=11;percent=10;default"
pagespeed ExperimentSpec "id=12;percent=10;default;enabled=defer_javascript"
```

</div>

Change one thing per group. When a group changes two things, you cannot tell which
of them made the difference.

### Compare with pages that are not optimized

A group without `default` and without a `level` gets no optimization filters:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RunExperiment on;
pagespeed ExperimentSpec "id=1;percent=50;default";
pagespeed ExperimentSpec "id=2;percent=50";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRunExperiment on
ModPagespeedExperimentSpec "id=1;percent=50;default"
ModPagespeedExperimentSpec "id=2;percent=50"
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RunExperiment on
pagespeed ExperimentSpec "id=1;percent=50;default"
pagespeed ExperimentSpec "id=2;percent=50"
```

</div>

Group 2 gets the HTML as your site wrote it, apart from the script that measures
load times. On nginx and Apache, its stylesheets, scripts and images are still
[optimized in place](/docs/cache-modes/), at their own address: that is the same for all
visitors, and an `ExperimentSpec` cannot change it. On IIS, the settings of a group can
also apply to these files. To compare with files that
are not optimized either, turn in-place optimization off for the whole site as long
as the experiment runs:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed InPlaceResourceOptimization off;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedInPlaceResourceOptimization off
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed InPlaceResourceOptimization off
```

</div>

### What a group can contain

Separate the parts with a semicolon and put the whole value between quotes.

| Part | Meaning |
| --- | --- |
| `id=N` | Required. A whole number from 1. Use every number once, also in later experiments. |
| `percent=N` | Required. The share of visitors, a whole number from 0 to 100. All groups together may not exceed 100. |
| `default` | Start from the filters you have configured. Without it, the group starts with none. Your other settings, such as image quality, apply in both cases. |
| `level=NAME` | Start from a [rewrite level](/docs/filter-selection/#rewritelevel), such as `CoreFilters`. It has no effect together with `default`. |
| `enabled=a,b` | Filters to add. |
| `disabled=a,b` | Filters to take away. |
| `options=Name=value,Name=value` | Other settings, for example `options=CssInlineMaxBytes=4096`. Only settings that can be set per directory or location. |
| `matches_device_type=mobile` | Only for `desktop`, `mobile` or `tablet`, or several with commas. Other visitors who draw this group stay outside the experiment. |
| `alternate_origin_domain=www.example.com:origin.example.com` | Fetch the files of the first host from the second one for this group. |

You can define up to 26 groups. `ga` and `slot`, from the time of Google's Universal
Analytics, have no effect any more: remove them.

### Check and load the configuration

On nginx:

```bash
sudo nginx -t && sudo systemctl reload nginx
```

On Apache:

```bash
sudo apachectl configtest && sudo apachectl graceful
```

IIS reads a changed `pagespeed.config` by itself. It has no configuration test: look for
warnings in the [message history](/docs/admin-console/#message-history).

A wrong or missing `id`, a missing `percent`, a number used twice, more than 100
percent in total or a setting that is not allowed in `options=` is refused. On nginx,
for example:

```text
"pagespeed" directive "ExperimentSpec id=2;percent=60" not a valid experiment spec
```

Read the rest of the output too. An unknown filter name or an unknown part gives
only a warning, and the group then runs without it. A wrong `level` name, or a
`percent` that is not a whole number, gives no message at all: with `percent=abc`
nobody gets the group.

## How visitors are assigned

A visitor draws a group at random with the first page. The choice is kept in a
cookie:

```text
Set-Cookie: PageSpeedExperiment=12; Expires=Thu, 31 Dec 2026 21:33:23 GMT; Domain=.www.example.com; Path=/
```

- **The value is the number of the group.** `0` means outside the experiment.
- **It lasts one week**, counted from the assignment. Later visits do not extend it.
  After that the visitor draws again, and can get another group.
- **It is valid for the host name of the page** and the names below it.
- **A visitor with `0` stays out** until the cookie expires, also when you raise the
  percentages or start another experiment in the meantime.
- **A client without cookies draws again on every request.** Most crawlers do that.

The cookie holds nothing but this number; whether you mention it or ask consent for
it is for you to decide.

For an experiment of more than a week, give the cookie a longer life. This is 30 days,
in milliseconds, on nginx and IIS:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed ExperimentCookieDurationMs 2592000000;
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed ExperimentCookieDurationMs 2592000000
```

</div>

Apache does not have this directive. There, add
`options=ExperimentCookieDurationMs=2592000000` to every group. The `0` of visitors
outside the experiment stays valid for one week.

## Join a group yourself {#join-a-group}

Look at each group before visitors get it. Give the groups `percent=0` first: nobody
is assigned then and nobody gets a cookie, but you can still join.

### With a cookie

This works on every server and needs no extra setting. Open your site, open the
browser's developer tools, and run this in the console with the number of the group:

```js
document.cookie = 'PageSpeedExperiment=12; domain=' + location.hostname + '; path=/; max-age=604800';
```

Reload the page. You stay in the group until you delete the cookie.

Visitors can do this too, so never use a group to hide something.

### With an address

On nginx and Apache, a link can do the same, which is easier for colleagues or on a
phone. A request may not choose a group by default, so set a token first:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RequestOptionOverride "choose-a-long-random-string";
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRequestOptionOverride "choose-a-long-random-string"
```

</div>

Then open the page with the number of the group and the token:

```text
https://www.example.com/?PageSpeedEnrollExperiment=12&PageSpeedRequestOptionOverride=choose-a-long-random-string
```

The answer sets the cookie, so the next pages need no parameters. Without the right
token you are not put in the group, and the page gives no error.

| Value | Effect |
| --- | --- |
| The number of a group | You are in that group. |
| `0` | You are outside the experiment. |
| `-1` | You draw again, like a new visitor. The result can be any group, or none. While all groups have `percent=0`, it is always `0`: delete the cookie before you raise the percentages. |

To leave the experiment, delete the `PageSpeedExperiment` cookie.

**Limit who can do this.** Someone with the token can change every
[PageSpeed option of a request](/docs/configuration/#request-options), not only the
group. Give it only to the people who test, and remove the line when they are done:
the token is in the address, so it also ends up in browser histories, access logs and
analytics.
Do not use `AllowAllRequestOptions on` for this on a public site: it lets every
visitor do the same without a token.

### Check that the groups differ

Every page in a group names the group in its measuring script. Ask for a page once
per group:

```bash
for g in 11 12; do
  curl -s -A 'Mozilla/5.0' -H "Cookie: PageSpeedExperiment=$g" https://www.example.com/ | grep -o 'exptid=[0-9]*'
done
```

This must print `exptid=11` and `exptid=12`. The same number twice means that a
[cache in front](#shared-cache) mixes the groups. No number at all means that the
experiment is not running for this page, or that the page's
[`Content-Security-Policy`](/docs/html-filters/#add_instrumentation) does not allow
the script.

Do not add other PageSpeed parameters, such as `?PageSpeedFilters=`, while you check:
a request that changes options is left out of the experiment.

## Caches

### The HTML cache of the optimizer {#html-cache}

The [HTML cache](/docs/html-cache/) stores the page as your site made it, and the
filters of the group run on every answer. The groups therefore stay apart, also when
the page comes from this cache.

The experiment cookie does have a side effect: a request with a cookie that the cache
does not know goes to your site. If you use the mode `serve-cached-html` and
[answer all visitors](/docs/html-cache-path-rules/#other-visitors-on-some-paths) from the
cache, they no longer get stored pages from the second page on, and your site has more
work. Then add the cookie to the ones the cache ignores. Do this only if your own site
does not read this cookie:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed DaemonHtmlCacheIgnoreCookie PageSpeedExperiment;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedDaemonHtmlCacheIgnoreCookie PageSpeedExperiment
```

</div>

### A cache or CDN in front of the server {#shared-cache}

**A shared cache that stores your HTML and does not know the groups makes the result
worthless.** It stores the page made for one group and gives it to everyone, while
the cookies of those visitors still name different groups.

By default this does not happen, because mod_pagespeed marks the HTML it rewrites as
not cacheable. It does happen when you store HTML on purpose: with
[`DownstreamCachePurgeLocationPrefix`](/docs/downstream-caching/), or with a rule in a
CDN such as "cache everything". Then do one of these for as long as the experiment
runs:

1. **Do not store HTML in that cache.** This is the simplest and the safest.
2. **Make the group part of the cache key**, and pass on every request without a known
   group, so that mod_pagespeed can assign one. Never store an answer with a
   `Set-Cookie` header: it would put everybody in the same group.

For the nginx `proxy_cache` from [the downstream caching guide](/docs/downstream-caching/#nginx-proxy_cache),
the second way takes two extra `map` blocks in `http`, with the numbers of your own
groups:

```nginx
map $http_cookie $ps_group {
    default "";
    "~*PageSpeedExperiment=.*PageSpeedExperiment=" "";
    "~(^|; )PageSpeedExperiment=0(;|$)"  0;
    "~(^|; )PageSpeedExperiment=11(;|$)" 11;
    "~(^|; )PageSpeedExperiment=12(;|$)" 12;
}
map $ps_group $ps_no_group {
    default  "";
    ""       1;
}
```

Keep the order of the lines: the first pattern passes on a request that has the cookie
more than once.

In the `location`, replace the lines for the key, the bypass and the storing:

```nginx
proxy_cache_key "$scheme$host$request_uri|$ps_capability_list|$ps_group";
proxy_cache_bypass $ps_should_beacon $ps_no_group $ps_session $http_authorization;
proxy_no_cache $ps_no_store $ps_no_group $ps_session $http_authorization;
```

`$ps_session` comes from the `map` in the downstream caching guide. Put the names of your own site's login
and session cookies in it, and
[exclude pages that differ per visitor](/docs/downstream-caching/#personal-pages).

With such a cache, a filter from the
[`PS-CapabilityList` table](/docs/downstream-caching/#ps-capabilitylist) works only when
the list names it. To test `defer_javascript`, add `dj` to the lists.

Purge the stored HTML when you start and when you end the experiment.

On nginx and Apache, stylesheets, scripts and images can stay in the cache or CDN. On
IIS, the answer for such a file can also set the experiment cookie: do not let the cache
store an answer with a `Set-Cookie` header. An optimized file has the
group in its address (`.pagespeed.a.` for the first group, `.pagespeed.b.` for the
second). On nginx and Apache, a file at its original address is the same for every group.

## Read the results

Decide before you start what you compare, for example the load time or the number of
orders, and how long you measure. Let the groups run at the same time and for whole
weeks. Compare the median and the 75th percentile rather than the average, which a few
very slow visits can change.

### In your analytics

The cookie is there on the first page view and scripts can read it. Send the number to
your analytics tool with your other data:

```html
<script data-pagespeed-no-defer>
  const match = document.cookie.match(/(?:^|; )PageSpeedExperiment=(\d+)/);
  const experimentGroup = match && match[1] !== '0' ? match[1] : null;
  // Send experimentGroup to your analytics tool, for example as a custom dimension.
</script>
```

Give your analytics script the same `data-pagespeed-no-defer` attribute. Otherwise
`defer_javascript` delays it in one group only.

### In the access log

Log the group that the browser sent. With a cache in front, do this on that cache:
the server behind it does not see the pages that come from the cache.

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
# In the http block:
log_format experiment '$remote_addr [$time_local] "$request" $status $request_time '
                      'group=$cookie_PageSpeedExperiment';

# In the server block:
access_log /var/log/nginx/experiment.log experiment;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
LogFormat "%h %t \"%r\" %>s %D group=%{PageSpeedExperiment}C" experiment
CustomLog ${APACHE_LOG_DIR}/experiment.log experiment
```

</div>

Use only lines with the number of one of your groups: `group=0` is outside the
experiment, and `group=-` is a first visit or a client without cookies, such as a
crawler. The times in this log are those of the server. They do not
show how fast the page was for the visitor.

### Load time reports

The pages of every group send a report with the load time and the Core Web Vitals to
the server ([`add_instrumentation`](/docs/html-filters/#add_instrumentation) is always on
in a group). nginx and IIS record these reports, for all groups together. On Apache,
the current version does not record them. The report names the group as `exptid`, but in
the body of the request, which an access log does not show. To compare groups, use
[your own analytics](#in-your-analytics).

### What mod_pagespeed does not do

- It keeps no numbers per group.
- It sends nothing to Google Analytics or another service.
- It does not say which group is better, and it does not end the experiment.

## End the experiment

1. Put the settings of the best group in your normal configuration, and turn the
   experiment off. For group 12 of the example:

<!-- platform: nginx -->

<div data-platform="nginx" data-platform-label="nginx">

```nginx
pagespeed RunExperiment off;
pagespeed EnableFilters defer_javascript;
```

</div>

<!-- platform: apache -->

<div data-platform="apache" data-platform-label="Apache">

```apache
ModPagespeedRunExperiment off
ModPagespeedEnableFilters defer_javascript
```

</div>

<!-- platform: iis -->

<div data-platform="iis" data-platform-label="IIS">

```text
pagespeed RunExperiment off
pagespeed EnableFilters defer_javascript
```

</div>

2. Remove the `ExperimentSpec` lines, and the token, log and cache settings you added
   for the experiment.
3. Check and reload the configuration, and purge HTML in a cache or CDN in front.

You do not have to remove the cookies: without an experiment they do nothing. Addresses
of optimized files from the experiment keep working.

**For a next experiment, use new numbers.** Visitors with an old number then draw again
with their next page. With the same number, visitors keep their old group and you mix
the results of two experiments. For the same reason, do not change the settings of a
group while it runs. Visitors with a `0` stay out until their cookie expires, so
wait that long before you start a larger experiment.

## See also

- [Filter selection](/docs/filter-selection/): what each level turns on.
- [Experiment directives](/docs/configuration/#area-experiments-and-analytics) in the
  configuration reference.
- [Downstream caching](/docs/downstream-caching/) and [CDN integration](/docs/cdn-integration/).
