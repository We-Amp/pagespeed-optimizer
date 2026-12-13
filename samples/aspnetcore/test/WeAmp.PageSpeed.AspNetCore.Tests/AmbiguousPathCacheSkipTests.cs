// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Text;
using Microsoft.AspNetCore.Http;
using Microsoft.Extensions.Logging;
using Microsoft.Extensions.Options;
using NSubstitute;
using Xunit;

namespace WeAmp.PageSpeed.AspNetCore.Tests;

/// <summary>
/// A request whose decoded path holds '%', '?' or '#' goes to the application
/// and is neither served from nor stored in the cache; other paths use the
/// cache as before.
/// </summary>
public class AmbiguousPathCacheSkipTests
{
    [Theory]
    [InlineData("", "/app.js?v=1")]   // from /app.js%3Fv=1
    [InlineData("", "/app.js#x")]     // from /app.js%23x
    [InlineData("", "/a%41.css")]     // from /a%2541.css
    [InlineData("", "/a%2Fb.css")]    // an encoded slash stays encoded
    [InlineData("/base?x", "/app.js")]
    [InlineData("/base%25", "/app.js")]
    public void PathSkipsCache_DecodedPercentQuestionMarkOrHash(
        string pathBase, string path)
    {
        var context = new DefaultHttpContext();
        context.Request.PathBase = new PathString(pathBase);
        context.Request.Path = new PathString(path);
        Assert.True(PageSpeedMiddleware.PathSkipsCache(context.Request));
    }

    [Theory]
    [InlineData("/a%2Fb.css")]
    [InlineData("/a%2fb.css")]
    [InlineData("/a/%2Fb.css")]
    [InlineData("/a%3Fb.css")]
    [InlineData("/a%23b.css")]
    [InlineData("/a%25b.css")]
    [InlineData("/a%00b.css")]
    public void PathSkipsCache_SyntaxEscapeInTheRawTarget(string rawTarget)
    {
        // Path as a server that decodes the escape would set it, without '%'.
        var context = new DefaultHttpContext();
        context.Request.Path = new PathString("/ab.css");
        context.Features.Get<Microsoft.AspNetCore.Http.Features.IHttpRequestFeature>()!
            .RawTarget = rawTarget;
        Assert.True(PageSpeedMiddleware.PathSkipsCache(context.Request));
    }

    [Theory]
    [InlineData("?a=1#x", "")]
    [InlineData("", "/ab.css?a=1#x")]
    [InlineData("", "/ab.css#x")]
    public void PathSkipsCache_HashInTheQueryOrTarget(string query, string rawTarget)
    {
        var context = new DefaultHttpContext();
        context.Request.Path = new PathString("/ab.css");
        context.Request.QueryString = new QueryString(query);
        context.Features.Get<Microsoft.AspNetCore.Http.Features.IHttpRequestFeature>()!
            .RawTarget = rawTarget;
        Assert.True(PageSpeedMiddleware.PathSkipsCache(context.Request));
    }

    [Theory]
    [InlineData("/ab.css")]
    [InlineData("/a%20b.css")]
    [InlineData("/m%C3%BC.css")]
    [InlineData("/ab.css?x=%2F%23%25")]
    [InlineData("/ab.css%")]
    public void RawPathHasSyntaxEscape_OrdinaryTargets(string rawTarget)
    {
        Assert.False(PageSpeedMiddleware.RawPathHasSyntaxEscape(rawTarget));
    }

    [Theory]
    [InlineData("", "/")]
    [InlineData("", "/app.js")]
    [InlineData("", "/a b.css")]
    [InlineData("", "/mü.css")]
    [InlineData("/base", "/app.js")]
    public void PathSkipsCache_OrdinaryPathsAreCached(
        string pathBase, string path)
    {
        var context = new DefaultHttpContext();
        context.Request.PathBase = new PathString(pathBase);
        context.Request.Path = new PathString(path);
        Assert.False(PageSpeedMiddleware.PathSkipsCache(context.Request));
    }

    [Theory]
    [InlineData("/app.js?v=1", "", false)]
    [InlineData("/app.js#x", "", false)]
    [InlineData("/a%41.css", "", false)]
    [InlineData("/app.js", "?v=1", true)]
    [InlineData("/app.js", "", true)]
    public async Task OnlyUnambiguousPathsReachTheCache(
        string path, string query, bool usesCache)
    {
        var cache = new CountingCache();
        var middleware = CreateMiddleware(cache, ctx =>
        {
            ctx.Response.StatusCode = 200;
            ctx.Response.ContentType = "text/css";
            ctx.Response.Headers.CacheControl = "public, max-age=600";
            var body = Encoding.UTF8.GetBytes("origin");
            return ctx.Response.Body.WriteAsync(body, 0, body.Length);
        });

        var context = new DefaultHttpContext();
        context.Request.Method = "GET";
        context.Request.Scheme = "http";
        context.Request.Host = new HostString("localhost");
        context.Request.Path = new PathString(path);
        context.Request.QueryString = new QueryString(query);
        var responseBody = new MemoryStream();
        context.Response.Body = responseBody;

        await middleware.InvokeAsync(context);

        // The application's response reaches the client either way.
        Assert.Equal("origin", Encoding.UTF8.GetString(responseBody.ToArray()));
        if (usesCache)
        {
            // Looked up. (Whether the miss is then stored depends on the
            // anonymous re-request, which this test host does not run.)
            Assert.True(cache.Reads > 0);
        }
        else
        {
            Assert.Equal(0, cache.Reads);
            Assert.Equal(0, cache.HintReads);
            Assert.Equal(0, cache.Writes);
        }
    }

    private static PageSpeedMiddleware CreateMiddleware(
        IPageSpeedCache cache, RequestDelegate next)
    {
        var options = Substitute.For<IOptionsMonitor<PageSpeedOptions>>();
        options.CurrentValue.Returns(new PageSpeedOptions { Enabled = true });
        var notifierOptions = Substitute.For<IOptionsMonitor<PageSpeedOptions>>();
        notifierOptions.CurrentValue.Returns(new PageSpeedOptions());
        var notifier = new WorkerNotificationService(
            notifierOptions,
            new WeAmp.PageSpeed.AspNetCore.Internal.InternalWorkerEndpoint(),
            Substitute.For<ILogger<WorkerNotificationService>>());
        return new PageSpeedMiddleware(
            next, options, Substitute.For<IHtmlProcessor>(), cache, notifier,
            Substitute.For<ILogger<PageSpeedMiddleware>>());
    }

    /// <summary>Counts every read and write the middleware asks for.</summary>
    private sealed class CountingCache : IPageSpeedCache
    {
        public int Reads { get; private set; }
        public int HintReads { get; private set; }
        public int Writes { get; private set; }

        WeAmp.PageSpeed.Native.SafeCacheHandle IPageSpeedCache.Handle =>
            throw new NotSupportedException(
                "Test fake has no native handle");

        public IReadResult? ReadBest(
            string url, string hostname, string scheme, uint mask)
        {
            Reads++;
            return null;
        }

        public IReadResult? ReadBestAgent(
            string url, string hostname, string scheme, uint mask,
            int agentEntitled)
        {
            Reads++;
            return null;
        }

        public int ReadSharedConfigAgentEntitled() => 0;

        public IReadResult? ReadAlternate(
            string url, string hostname, string scheme, byte alternateId)
        {
            Reads++;
            return null;
        }

        public IReadResult? ReadEarlyHints(
            string url, string hostname, string scheme)
        {
            HintReads++;
            return null;
        }

        public CacheWriter BeginWrite(
            string url, string hostname, string scheme, CacheWriteParams p)
        {
            Writes++;
            throw new NotSupportedException(
                "Test fake does not support writes");
        }

        public CacheWriter BeginWriteSentinel(
            string url, string hostname, string scheme, byte sentinelId,
            ulong contentLength)
        {
            Writes++;
            throw new NotSupportedException(
                "Test fake does not support writes");
        }

        public CacheStats GetStats() =>
            new(0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0);

        public void RecordServeHit(
            PageSpeedContentType type, uint originalBytes,
            ulong optimizedBytes, uint mask) { }

        public void Dispose() { }
    }
}
