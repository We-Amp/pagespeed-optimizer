// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Collections.Concurrent;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;
using NSubstitute;
using WeAmp.PageSpeed.AspNetCore.Internal;
using WeAmp.PageSpeed.Native;
using Xunit;

namespace WeAmp.PageSpeed.AspNetCore.Tests;

/// <summary>
/// When a stored page or file is used without asking the application: only
/// within the lifetime the application stated, or, when it stated none, the
/// one the options give for that type. Runs the standalone middleware (no
/// worker) with the real native cache.
/// </summary>
public class EntryReuseTests : IDisposable
{
    private const string Head =
        "<!doctype html><html><head><link rel=\"stylesheet\" href=\"/open.css\">";
    private const string Rest =
        "</head><body><header>Top</header><main><p>Hello</p></main>";
    private const string Plain = Head + Rest + "</body></html>";
    private const string WithToken = Head + Rest +
        "<form method=\"post\"><input type=\"hidden\" " +
        "name=\"__RequestVerificationToken\" value=\"CfDJ8abc\"></form></body></html>";
    private const string WithNoncePolicy = Head +
        "<meta http-equiv=\"Content-Security-Policy\" " +
        "content=\"script-src 'nonce-r4nd0m'\">" + Rest + "</body></html>";

    private readonly string _dir =
        Path.Combine(Path.GetTempPath(), $"ps_reuse_{Guid.NewGuid():N}");
    private readonly ConcurrentDictionary<string, int> _visitors = new();
    private readonly ConcurrentDictionary<string, int> _anonymous = new();

    public void Dispose()
    {
        try { Directory.Delete(_dir, recursive: true); } catch { }
    }

    private async Task<WebApplication> StartAsync(
        string type, string body, (string Name, string Value)[] headers,
        int htmlMaxAge = 0, int cssMaxAge = 300, int imageMaxAge = 1800)
    {
        var builder = WebApplication.CreateBuilder(Array.Empty<string>());
        builder.WebHost.UseTestServer();
        builder.Logging.SetMinimumLevel(LogLevel.Warning);
        builder.Services.AddPageSpeed(opts =>
        {
            opts.Cache.VolumePath = Path.Combine(_dir, "volume.dat");
            opts.Cache.VolumeSizeBytes = 16 * 1024 * 1024;
            opts.Worker.AutoStart = false;
            opts.HtmlMaxAgeSeconds = htmlMaxAge;
            opts.CssMaxAgeSeconds = cssMaxAge;
            opts.ImageMaxAgeSeconds = imageMaxAge;
        });
        var app = builder.Build();
        app.UsePageSpeed();
        app.MapGet("/open.css", (HttpContext ctx) =>
        {
            ctx.Response.Headers.CacheControl = "public, max-age=3600";
            return Results.Text("header{background:#0a0a0a}", "text/css");
        });
        app.MapGet("/x", (HttpContext ctx) =>
        {
            // The middleware's own anonymous request is counted apart.
            var seen = AgentSelfFetch.Label.Equals(ctx.Connection.RemoteIpAddress)
                ? _anonymous : _visitors;
            seen.AddOrUpdate("/x", 1, (_, n) => n + 1);
            foreach (var (name, value) in headers) ctx.Response.Headers[name] = value;
            return Results.Bytes(System.Text.Encoding.UTF8.GetBytes(body), type);
        });
        await app.StartAsync();
        await SendAsync(app, "/open.css");
        return app;
    }

    private static async Task<HttpContext> SendAsync(
        WebApplication app, string path, string? header = null, string value = "")
    {
        var ctx = await app.GetTestServer().SendAsync(c =>
        {
            c.Request.Method = "GET";
            c.Request.Scheme = "https";
            c.Request.Host = new HostString("localhost");
            c.Request.Path = path;
            c.Request.Headers.Accept = "text/html";
            if (header != null) c.Request.Headers[header] = value;
        });
        Assert.Equal(StatusCodes.Status200OK, ctx.Response.StatusCode);
        await new StreamReader(ctx.Response.Body).ReadToEndAsync();
        return ctx;
    }

    private static (string, string)[] H(string? name, string? value) =>
        name == null ? Array.Empty<(string, string)>() : new[] { (name, value!) };

    // Two visits; the second is either served from the store or answered by
    // the application.
    private async Task CheckAsync(WebApplication app, bool reused)
    {
        try
        {
            await SendAsync(app, "/x");
            var second = await SendAsync(app, "/x");
            Assert.Equal(reused, second.Response.Headers["X-PageSpeed"] == "HIT");
            Assert.Equal(reused ? 1 : 2, _visitors["/x"]);
            if (!reused)
                Assert.False(_anonymous.ContainsKey("/x"),
                    "asked again for a response that is not stored");
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    [NativeLibTheory]
    [InlineData(null, null, false)]
    [InlineData("Cache-Control", "no-cache", false)]
    [InlineData("Cache-Control", "max-age=0", false)]
    [InlineData("Cache-Control", "s-maxage=0, max-age=60", false)]
    [InlineData("Cache-Control", "public", false)]
    [InlineData("Cache-Control", "max-age=60, private", false)]
    [InlineData("Pragma", "no-cache", false)]
    [InlineData("Expires", "0", false)]
    [InlineData("Expires", "Thu, 01 Jan 1970 00:00:00 GMT", false)]
    [InlineData("Cache-Control", "max-age=60", true)]
    [InlineData("Cache-Control", "max-age=0, s-maxage=60", true)]
    [InlineData("Expires", "Fri, 31 Dec 2094 23:59:59 GMT", true)]
    public async Task Page_IsReusedOnlyWithinItsStatedLifetime(
        string? name, string? value, bool reused) =>
        await CheckAsync(await StartAsync("text/html", Plain, H(name, value)), reused);

    [NativeLibTheory]
    [InlineData("text/css", null, null, true)]
    [InlineData("text/css", "Cache-Control", "no-cache", false)]
    [InlineData("text/css", "Cache-Control", "max-age=0", false)]
    [InlineData("text/css", "Expires", "0", false)]
    [InlineData("application/javascript", null, null, true)]
    [InlineData("application/javascript", "Pragma", "no-cache", false)]
    [InlineData("image/gif", null, null, true)]
    [InlineData("image/gif", "Cache-Control", "no-cache", false)]
    public async Task File_IsReusedOnlyWithinItsLifetime(
        string type, string? name, string? value, bool reused) =>
        await CheckAsync(
            await StartAsync(type, "header{color:#0a0a0a}", H(name, value)), reused);

    [NativeLibTheory]
    [InlineData("text/css")]
    [InlineData("image/gif")]
    public async Task File_WithADefaultOfZero_IsNotReused(string type) =>
        await CheckAsync(
            await StartAsync(type, "header{color:#0a0a0a}", H(null, null),
                             cssMaxAge: 0, imageMaxAge: 0), reused: false);

    [NativeLibTheory]
    [InlineData("max-age=1")]
    [InlineData("s-maxage=1, max-age=60")]
    public async Task Entry_IsNotReusedAfterItsLifetime(string cacheControl)
    {
        foreach (var (type, body) in new[]
                 { ("text/html", Plain), ("text/css", "header{color:#0a0a0a}") })
        {
            _visitors.Clear();
            var app = await StartAsync(type, body, H("Cache-Control", cacheControl));
            try
            {
                await SendAsync(app, "/x");
                await Task.Delay(TimeSpan.FromSeconds(2.2));
                var second = await SendAsync(app, "/x");
                Assert.NotEqual("HIT", second.Response.Headers["X-PageSpeed"].ToString());
                Assert.Equal(2, _visitors["/x"]);
            }
            finally
            {
                await app.StopAsync();
                await app.DisposeAsync();
            }
            Directory.Delete(_dir, recursive: true);
        }
    }

    [NativeLibFact]
    public async Task Entry_OldWhenItArrived_IsNotReused() =>
        await CheckAsync(await StartAsync("text/css", "header{color:#0a0a0a}",
            new[] { ("Cache-Control", "max-age=60"), ("Age", "61") }), reused: false);

    // With the operator's lifetime for pages that state none.
    [NativeLibTheory]
    [InlineData(Plain, true)]
    [InlineData(WithToken, false)]
    [InlineData(WithNoncePolicy, false)]
    public async Task Page_WithTheOperatorsLifetime(string body, bool reused)
    {
        var app = await StartAsync("text/html", body, H(null, null), htmlMaxAge: 60);
        try
        {
            await SendAsync(app, "/x");
            var second = await SendAsync(app, "/x");
            Assert.Equal(reused, second.Response.Headers["X-PageSpeed"] == "HIT");
            Assert.Equal(reused ? 1 : 2, _visitors["/x"]);
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    // What the application states goes before the option, also when it is not
    // a Cache-Control header.
    [NativeLibTheory]
    [InlineData("Cache-Control", "no-cache")]
    [InlineData("Cache-Control", "public")]
    [InlineData("Pragma", "no-cache")]
    [InlineData("Expires", "0")]
    [InlineData("Expires", "Thu, 01 Jan 1970 00:00:00 GMT")]
    public async Task Page_StatedNotReusable_IgnoresTheOperatorsLifetime(
        string name, string value) =>
        await CheckAsync(await StartAsync("text/html", Plain, H(name, value),
                                          htmlMaxAge: 60), reused: false);

    [NativeLibTheory]
    [InlineData("Authorization", "Bearer a", null, false)]
    [InlineData("Authorization", "Bearer a", "max-age=60", false)]
    [InlineData("Authorization", "Bearer a", "public, max-age=60", true)]
    [InlineData("Cookie", "a=b", null, false)]
    [InlineData("Cookie", "a=b", "max-age=60", false)]
    [InlineData("Cookie", "a=b", "public, max-age=60", true)]
    public async Task Page_ForARequestWithCredentials(
        string header, string value, string? cacheControl, bool reused)
    {
        var app = await StartAsync("text/html", Plain,
            H(cacheControl == null ? null : "Cache-Control", cacheControl),
            htmlMaxAge: 60);
        try
        {
            await SendAsync(app, "/x");
            var second = await SendAsync(app, "/x", header, value);
            Assert.Equal(reused, second.Response.Headers["X-PageSpeed"] == "HIT");
            var third = await SendAsync(app, "/x");
            Assert.Equal("HIT", third.Response.Headers["X-PageSpeed"].ToString());
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    // The operator's lifetime does not make the answer to such a request one
    // that is stored.
    [NativeLibTheory]
    [InlineData("Authorization", "Bearer a")]
    [InlineData("Cookie", "a=b")]
    public async Task Page_IsNotStoredForARequestWithCredentials(
        string header, string value)
    {
        var app = await StartAsync("text/html", Plain, H(null, null), htmlMaxAge: 60);
        try
        {
            await SendAsync(app, "/x", header, value);
            var second = await SendAsync(app, "/x");
            Assert.NotEqual("HIT", second.Response.Headers["X-PageSpeed"].ToString());
            var third = await SendAsync(app, "/x");
            Assert.Equal("HIT", third.Response.Headers["X-PageSpeed"].ToString());
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    [NativeLibFact]
    public async Task Entry_IsStoredAgainAfterItsLifetime()
    {
        var headers = H("Cache-Control", "max-age=1");
        var app = await StartAsync("text/html", Plain, headers);
        try
        {
            await SendAsync(app, "/x");
            await Task.Delay(TimeSpan.FromSeconds(2.2));
            headers[0] = ("Cache-Control", "max-age=60");
            var second = await SendAsync(app, "/x");
            Assert.NotEqual("HIT", second.Response.Headers["X-PageSpeed"].ToString());
            var third = await SendAsync(app, "/x");
            Assert.Equal("HIT", third.Response.Headers["X-PageSpeed"].ToString());
            Assert.Equal(2, _visitors["/x"]);
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    // The worker cannot know the option, so the entry carries it; what the
    // application states itself is stored as stated.
    [NativeLibTheory]
    [InlineData(null, 60, 60u)]
    [InlineData(null, 0, null)]
    [InlineData("max-age=30", 60, 0u)]
    public async Task StoredPage_CarriesTheOperatorsLifetime(
        string? cacheControl, int htmlMaxAge, uint? noted)
    {
        var app = await StartAsync("text/html", Plain,
            H(cacheControl == null ? null : "Cache-Control", cacheControl),
            htmlMaxAge: htmlMaxAge);
        try
        {
            await SendAsync(app, "/x");
            var cache = app.Services.GetRequiredService<IPageSpeedCache>();
            using var entry = cache.ReadAlternate("/x", "localhost", "https", 0x08);
            Assert.Equal(noted, entry?.OriginSMaxage);
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    // The application said that the page may be shared: a token in it is the
    // application's choice; a nonce is never one for two responses.
    [NativeLibTheory]
    [InlineData(WithToken, true)]
    [InlineData(WithNoncePolicy, false)]
    public async Task Page_WithItsOwnLifetime(string body, bool reused)
    {
        var app = await StartAsync("text/html", body, H("Cache-Control", "max-age=60"));
        try
        {
            await SendAsync(app, "/x");
            var second = await SendAsync(app, "/x");
            Assert.Equal(reused, second.Response.Headers["X-PageSpeed"] == "HIT");
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    [NativeLibFact]
    public async Task FileHit_StatesNoLongerLifetimeThanTheApplication()
    {
        var app = await StartAsync("text/css", "header{color:#0a0a0a}",
                                   H("Cache-Control", "max-age=60"));
        try
        {
            await SendAsync(app, "/x");
            var second = await SendAsync(app, "/x");
            Assert.Equal("HIT", second.Response.Headers["X-PageSpeed"].ToString());
            Assert.Contains("max-age=60", second.Response.Headers.CacheControl.ToString());
        }
        finally
        {
            await app.StopAsync();
            await app.DisposeAsync();
        }
    }

    // An optimized variant keeps the lifetime of the response it was made
    // from. When the response was stored again since, that one is served.
    [NativeLibTheory]
    [InlineData(-10, true)]
    [InlineData(-100, false)]
    [InlineData(null, false)]
    public async Task StaleVariant_GivesWayToAFreshRecordedResponse(
        int? recordedAt, bool reused)
    {
        var cache = new TwoEntryCache
        {
            Best = Entry("old", -100),
            Recorded = recordedAt is int at ? Entry("new", at) : null,
        };
        var (body, header, _) = await ServeAsync(cache, maxAge: 60);
        Assert.Equal(reused ? "HIT" : "MISS", header);
        Assert.Equal(reused ? "new" : "application", body);
    }

    // The variants of the earlier response are renewed by the worker only
    // when it hears that the response was stored again.
    [NativeLibTheory]
    [InlineData("text/css", "a{color:red}")]
    [InlineData("text/html", Plain)]
    public async Task StoredAgain_TellsTheWorkerThatTheResponseWasRefreshed(
        string type, string body)
    {
        Directory.CreateDirectory(_dir);
        using var cache = new PageSpeedCache(new WeAmp.PageSpeed.PageSpeedCacheOptions
        {
            VolumePath = Path.Combine(_dir, "volume.dat"),
            VolumeSizeBytes = 16 * 1024 * 1024,
        });
        await ServeAsync(cache, 3600, "/open.css", "text/css", "header{color:red}");
        var (_, _, first) = await ServeAsync(cache, 1, "/x", type, body);
        await Task.Delay(TimeSpan.FromSeconds(2.2));
        var (_, _, second) = await ServeAsync(cache, 1, "/x", type, body);
        Assert.NotEqual(WorkerNotificationService.OriginRefreshedMask, Assert.Single(first));
        Assert.Equal(WorkerNotificationService.OriginRefreshedMask, Assert.Single(second));
    }

    private static async Task<(string Body, string Header, List<uint> Masks)> ServeAsync(
        IPageSpeedCache cache, int maxAge, string path = "/x", string type = "text/css",
        string body = "application")
    {
        var monitor = Substitute.For<IOptionsMonitor<PageSpeedOptions>>();
        monitor.CurrentValue.Returns(new PageSpeedOptions { Enabled = true });
        var notifier = new WorkerNotificationService(
            monitor, new InternalWorkerEndpoint(),
            Substitute.For<ILogger<WorkerNotificationService>>());
        var builder = WebApplication.CreateBuilder();
        builder.WebHost.UseTestServer();
        await using var web = builder.Build();
        web.Use(next => new PageSpeedMiddleware(
            next, monitor, new HtmlProcessor(cache, monitor), cache, notifier,
            Substitute.For<ILogger<PageSpeedMiddleware>>()).InvokeAsync);
        web.Run(async ctx =>
        {
            ctx.Response.ContentType = type;
            ctx.Response.Headers.CacheControl = $"public, max-age={maxAge}";
            await ctx.Response.WriteAsync(body);
        });
        await web.StartAsync();
        var response = await web.GetTestClient().GetAsync(path);
        var text = await response.Content.ReadAsStringAsync();
        await web.StopAsync();
        var masks = new List<uint>();
        while (notifier.TryTakePendingMask(out var mask)) masks.Add(mask);
        return (text, string.Join(",", response.Headers.GetValues("X-PageSpeed")), masks);
    }

    private static StoredEntry Entry(string body, int storedAt) => new()
    {
        ContentMemory = System.Text.Encoding.UTF8.GetBytes(body),
        CacheInsertedAt = (uint)(DateTimeOffset.UtcNow.ToUnixTimeSeconds() + storedAt),
    };

    private sealed class StoredEntry : IReadResult
    {
        public ReadOnlyMemory<byte> ContentMemory { get; init; }
        public uint Mask => 0x08;
        public PageSpeedContentType ContentType => PageSpeedContentType.Css;
        public string? OriginContentType => "text/css";
        public byte Flags => CacheFlags.HeadersClassified | CacheFlags.AnonymousRecorded;
        public bool NeedsRevalidation => false;
        public ushort OriginCcFlags => CacheControlCcFlags.HeaderPresent;
        public uint OriginMaxAge => 60;
        public bool RevalidationRequired => false;
        public uint CacheInsertedAt { get; init; }
        public uint OriginContentLength => 0;
        public bool IsWorkerProcessed => false;
        public bool RenewLease() => false;
        public void Dispose() { }
    }

    private sealed class TwoEntryCache : IPageSpeedCache
    {
        public IReadResult? Best { get; init; }
        public IReadResult? Recorded { get; init; }
        SafeCacheHandle IPageSpeedCache.Handle => throw new NotSupportedException();
        public IReadResult? ReadBest(string url, string hostname, string scheme, uint mask) => Best;
        public IReadResult? ReadBestAgent(
            string url, string hostname, string scheme, uint mask, int e) => Best;
        public int ReadSharedConfigAgentEntitled() => 0;
        public IReadResult? ReadAlternate(string url, string hostname, string scheme, byte id) =>
            id == 0x08 ? Recorded : null;
        public IReadResult? ReadEarlyHints(string url, string hostname, string scheme) => null;
        public CacheWriter BeginWrite(
            string url, string hostname, string scheme, CacheWriteParams p) =>
            throw new NotSupportedException();
        public CacheWriter BeginWriteSentinel(
            string url, string hostname, string scheme, byte id, ulong len) =>
            throw new NotSupportedException();
        public CacheStats GetStats() => new(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);
        public void RecordServeHit(PageSpeedContentType t, uint o, ulong b, uint m) { }
        public void Dispose() { }
    }
}
