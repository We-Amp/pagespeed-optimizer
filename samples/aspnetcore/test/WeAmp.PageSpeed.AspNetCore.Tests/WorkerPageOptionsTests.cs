// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Diagnostics;
using System.Text.Json;
using System.Text.RegularExpressions;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Http;
using Microsoft.AspNetCore.TestHost;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using WeAmp.PageSpeed.AspNetCore.Internal;
using Xunit;
using Xunit.Abstractions;

namespace WeAmp.PageSpeed.AspNetCore.Tests;

/// <summary>
/// The <c>Html</c> options hold for the page the worker stores, not only for
/// the first answer, which the middleware optimizes itself.
///
/// Full stack: the real middleware and native cache with the auto-started
/// <c>factory_worker</c>. Runs whenever the native assets are present;
/// reported as skipped otherwise, or fails when
/// <c>PAGESPEED_E2E_REQUIRE_NATIVE=1</c>.
/// </summary>
[Collection(WorkerSubprocessCollection.Name)]
public class WorkerPageOptionsTests
{
    // A 3x2 PNG.
    private static readonly byte[] Png = Convert.FromBase64String(
        "iVBORw0KGgoAAAANSUhEUgAAAAMAAAACCAIAAAASFvFNAAAAG0lEQVR4nGM4wcBwgiHqBMMWhhNyQBR1Qm4LAEQqBydvw2AFAAAAAElFTkSuQmCC");

    private const string SheetCss = ".hero   {   color :  #4d5e6f ;   }";

    private static readonly string PageHtml =
        "<!DOCTYPE html><html lang=\"en\"><head><title>Options</title>"
        + "<link rel=\"stylesheet\" href=\"/site.css\">"
        + "<script src=\"https://cdn.example.net/a.js\" async></script></head><body>"
        + "<h1 class=\"hero\">Hello</h1>"
        + string.Concat(Enumerable.Range(1, 7).Select(i => $"<img src=\"/{i}.png\" alt=\"\">"))
        + "</body></html>";

    private readonly ITestOutputHelper _output;

    public WorkerPageOptionsTests(ITestOutputHelper output)
    {
        _output = output;
    }

    [WorkerFact]
    public Task ImageDimensions_NoAllowedHosts_AreInTheStoredPage() =>
        AssertImageDimensionsAsync(null);

    [WorkerFact]
    public Task ImageDimensions_AnyHostAllowed_AreInTheStoredPage() =>
        AssertImageDimensionsAsync("*");

    private async Task AssertImageDimensionsAsync(string? allowedHosts)
    {
        var (page, _) = await StoredPageAsync(
            allowedHosts, o => o.Html.EnableImageDimensions = true);

        Assert.Equal(7, Regex.Matches(page, "<img[^>]* width=\"3\" height=\"2\"").Count);
    }

    [WorkerFact]
    public async Task Defaults_StoredPageHasTheFeaturesThatAreOn()
    {
        var (page, css) = await StoredPageAsync("*", _ => { });

        Assert.DoesNotContain("width=", page);
        Assert.Contains("loading=\"lazy\"", page);
        Assert.Contains("rel=\"preload\"", page);
        Assert.Contains("rel=\"preconnect\"", page);
        Assert.NotEqual(SheetCss, css);
    }

    [WorkerFact]
    public async Task SwitchedOff_StoredPageDoesNotHaveThem()
    {
        var (page, _) = await StoredPageAsync("*", o =>
        {
            o.Html.EnableLazyLoad = false;
            o.Html.EnableLcpPreload = false;
            o.Html.EnablePreconnect = false;
            // Something for the worker to change, so the wait ends.
            o.Html.EnableImageDimensions = true;
        });

        Assert.DoesNotContain("loading=\"lazy\"", page);
        Assert.DoesNotContain("rel=\"preload\"", page);
        Assert.DoesNotContain("rel=\"preconnect\"", page);
    }

    [WorkerFact]
    public async Task MaxCssSize_HoldsForTheWorker()
    {
        var (_, css) = await StoredPageAsync(
            "*", o => o.Html.MaxCssSizeBytes = 16, sheetIsSkipped: true);

        Assert.Equal(SheetCss, css);
    }

    /// <summary>
    /// The page and the stylesheet as served from the cache once the worker
    /// has processed them. The images are requested before the page.
    /// </summary>
    private async Task<(string Page, string Css)> StoredPageAsync(
        string? allowedHosts, Action<PageSpeedOptions> configure, bool sheetIsSkipped = false)
    {
        Assert.True(NativeAssetsFixture.TryStage(_output, out var skipReason), skipReason);

        var cacheDir = Path.Combine(
            Path.GetTempPath(), $"ps_page_options_{Guid.NewGuid():N}");
        Directory.CreateDirectory(cacheDir);
        try
        {
            var builder = WebApplication.CreateBuilder(Array.Empty<string>());
            builder.WebHost.UseTestServer();
            builder.Logging.SetMinimumLevel(LogLevel.Warning);
            if (allowedHosts != null) builder.Configuration["AllowedHosts"] = allowedHosts;
            builder.Services.AddPageSpeed(opts =>
            {
                opts.Cache.VolumePath = Path.Combine(cacheDir, "volume.dat");
                opts.Cache.VolumeSizeBytes = 64 * 1024 * 1024;
                configure(opts);
            });

            await using var app = builder.Build();
            app.UsePageSpeed();
            app.MapGet("/site.css", (HttpContext ctx) =>
            {
                ctx.Response.Headers.CacheControl = "public, max-age=3600";
                return Results.Text(SheetCss, "text/css");
            });
            app.MapGet("/{n:int}.png", (HttpContext ctx) =>
            {
                ctx.Response.Headers.CacheControl = "public, max-age=3600";
                return Results.Bytes(Png, "image/png");
            });
            app.MapGet("/", (HttpContext ctx) =>
            {
                ctx.Response.Headers.CacheControl = "public, max-age=600";
                return Results.Content(PageHtml, "text/html");
            });

            await app.StartAsync();
            try
            {
                var endpoint = app.Services.GetRequiredService<InternalWorkerEndpoint>();
                var apiPort = await endpoint.Ready.WaitAsync(TimeSpan.FromSeconds(30));
                using var workerClient = new HttpClient
                {
                    BaseAddress = new Uri($"http://127.0.0.1:{apiPort}"),
                    Timeout = TimeSpan.FromSeconds(10),
                };
                await WaitForWorkerReadyAsync(workerClient);

                using var client = app.GetTestClient();
                client.BaseAddress = new Uri("https://localhost/");

                await GetUntilStoredAsync(client, "/site.css");
                for (var i = 1; i <= 7; i++)
                    await GetUntilStoredAsync(client, $"/{i}.png");

                var first = await GetPageAsync(client);
                _output.WriteLine($"first response ({first.State}):\n{first.Body}");
                var stats = await PollStatsAsync(
                    workerClient, TimeSpan.FromSeconds(60), s => s.Html >= 1 && (sheetIsSkipped || s.Css >= 1));
                // A skipped stylesheet is not counted: leave a worker that does
                // process it the time to.
                if (sheetIsSkipped) await Task.Delay(TimeSpan.FromSeconds(2));
                _output.WriteLine($"/v1/stats: {stats}");

                // The worker's page replaces the one the middleware stored;
                // wait (bounded) for the served page to change.
                var served = await GetPageAsync(client);
                var watch = Stopwatch.StartNew();
                while (served.Body == first.Body && watch.Elapsed < TimeSpan.FromSeconds(15))
                {
                    await Task.Delay(250);
                    served = await GetPageAsync(client);
                }
                _output.WriteLine($"served ({served.State}):\n{served.Body}");
                Assert.Equal("HIT", served.State);
                return (served.Body, await client.GetStringAsync("/site.css"));
            }
            finally
            {
                await app.StopAsync();
            }
        }
        finally
        {
            try { Directory.Delete(cacheDir, recursive: true); } catch { }
        }
    }

    private static async Task GetUntilStoredAsync(HttpClient client, string url)
    {
        var deadline = DateTime.UtcNow.AddSeconds(30);
        while (true)
        {
            using var response = await client.GetAsync(url);
            response.EnsureSuccessStatusCode();
            if (response.Headers.TryGetValues("X-PageSpeed", out var state)
                && state.Contains("HIT")) return;
            Assert.True(DateTime.UtcNow < deadline, $"{url} was not stored");
            await Task.Delay(100);
        }
    }

    private static async Task<(string State, string Body)> GetPageAsync(HttpClient client)
    {
        var request = new HttpRequestMessage(HttpMethod.Get, "/");
        request.Headers.Accept.ParseAdd("text/html");
        using var response = await client.SendAsync(request);
        response.EnsureSuccessStatusCode();
        var state = response.Headers.TryGetValues("X-PageSpeed", out var v)
            ? string.Join(",", v) : "";
        return (state, await response.Content.ReadAsStringAsync());
    }

    private static async Task WaitForWorkerReadyAsync(HttpClient client)
    {
        for (int i = 0; i < 60; i++)
        {
            try
            {
                using var r = await client.GetAsync("/v1/stats");
                if (r.IsSuccessStatusCode) return;
            }
            catch (HttpRequestException) { }
            catch (TaskCanceledException) { }
            await Task.Delay(500);
        }
        throw new TimeoutException(
            $"worker /v1/stats never reached 200 within ~30s on {client.BaseAddress}");
    }

    private readonly record struct StatsSnapshot(long Css, long Html);

    private static async Task<string> PollStatsAsync(
        HttpClient client, TimeSpan timeout, Func<StatsSnapshot, bool> until)
    {
        var deadline = DateTime.UtcNow + timeout;
        var last = "";
        while (DateTime.UtcNow < deadline)
        {
            using var r = await client.GetAsync("/v1/stats");
            last = await r.Content.ReadAsStringAsync();
            using var doc = JsonDocument.Parse(last);
            var root = doc.RootElement;
            var snap = new StatsSnapshot(
                Count(root, "css"), Count(root, "html"));
            if (until(snap)) return last;
            await Task.Delay(500);
        }
        throw new TimeoutException($"worker did not process the page: {last}");

        static long Count(JsonElement root, string type) =>
            root.GetProperty("by_type").GetProperty(type).GetProperty("count").GetInt64();
    }
}
