// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Reflection;
using System.Runtime.InteropServices;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;
using WeAmp.PageSpeed.AspNetCore.Internal;
using Xunit;

namespace WeAmp.PageSpeed.AspNetCore.Tests;

/// <summary>
/// Every option is either passed to the worker the package starts, or listed
/// here with the reason why not. A new option fails
/// <see cref="EveryOption_IsPassedToTheWorkerOrListed"/> until it is in one
/// of the two lists.
/// </summary>
public class WorkerOptionArgumentsTests
{
    // Option, a value other than the default, the arguments it must give.
    private static readonly (string Option, object Value, string[] Arguments)[] Passed =
    {
        ("Cache.VolumePath", "", new[] { "--cache-path", "{dir}/other.vol" }),
        ("Cache.VolumeSizeBytes", 134217728UL, new[] { "--cache-size", "134217728" }),
        ("Html.EnableImageDimensions", true, new[] { "--enable-image-dimensions" }),
        ("Html.EnableLazyLoad", false, new[] { "--no-lazy-load-images" }),
        ("Html.EnableLcpPreload", false, new[] { "--no-lcp-preload" }),
        ("Html.EnablePreconnect", false, new[] { "--no-preconnect-injection" }),
        ("Html.MaxHtmlSizeBytes", 1000000, new[] { "--max-html-size", "1000000" }),
        ("Html.MaxCssSizeBytes", 200000, new[] { "--max-css-size", "200000" }),
        ("Worker.SocketPath", "", new[] { "--socket", "{dir}/other.vol" }),
        ("Worker.ApiPort", 45678, new[] { "--api-port", "45678" }),
        ("Worker.BlockPurges", "whole", new[] { "--block-purges", "whole" }),
        ("Worker.LogLevel", "warning", new[] { "--log-level", "warning" }),
        ("Worker.ConsoleDir", "", new[] { "--console-dir", "{dir}/other.vol" }),
    };

    private const string Middleware = "used by the middleware only";
    private const string Obsolete = "obsolete, has no effect";

    private static readonly Dictionary<string, string> NotPassed = new()
    {
        ["Enabled"] = "decides whether the worker is started",
        ["Worker.AutoStart"] = "decides whether the worker is started",
        ["Html.EnableCriticalCss"] = "the worker has no switch for it",
        ["Html.EnableSpeculationRules"] =
            "the worker's switch does nothing without warm-up requests, which the package does not send",
        ["Html.EnableAsyncCss"] =
            "the worker defers only after browser analysis, which the package does not switch on",
        ["Html.EnableScriptDeferral"] = Obsolete,
        ["Html.Viewport"] = Middleware,
        ["EnableAgentOptimize"] = "needs a worker of your own with --agent-optimize",
        ["AgentContentSignal"] = Middleware,
        ["ExcludePaths"] = Middleware,
        ["RecordResponses"] = Middleware,
        ["MaxResponseBufferBytes"] = Middleware,
        ["MaxAssetCacheBytes"] = Middleware,
        ["CacheMode"] = Middleware,
        ["CssMaxAgeSeconds"] = Middleware,
        ["ImageMaxAgeSeconds"] = Middleware,
        ["HtmlMaxAgeSeconds"] = Middleware,
        ["IgnoreClientDirectives"] = Middleware,
        ["Cache.EnableChecksum"] = Middleware,
        ["Cache.RamCacheSizeBytes"] = Middleware,
        ["Cache.MaxMetadataSizeBytes"] = Middleware,
        ["Console.Enabled"] = Middleware,
        ["Console.MountPath"] = Middleware,
        ["Console.RequireHttps"] = Middleware,
        ["LicenseKey"] = Obsolete,
        ["Worker.LicenseRenewalUrl"] = Obsolete,
    };

    public static IEnumerable<object[]> PassedOptions() =>
        Passed.Select(p => new object[] { p.Option });

    [Fact]
    public void EveryOption_IsPassedToTheWorkerOrListed()
    {
        var options = OptionNames(typeof(PageSpeedOptions), "").Order().ToArray();
        var listed = Passed.Select(p => p.Option).Concat(NotPassed.Keys).Order().ToArray();
        Assert.Equal(options, listed);
    }

    [Theory]
    [MemberData(nameof(PassedOptions))]
    public async Task Option_IsPassedToTheWorker(string option)
    {
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows)) return;

        var (_, value, expected) = Passed.Single(p => p.Option == option);
        var dir = Directory.CreateTempSubdirectory("ps-worker-args-").FullName;
        try
        {
            var path = Path.Combine(dir, "other.vol");
            var options = BaseOptions(dir);
            Set(options, option, value is "" ? path : value);

            var arguments = await StartAndReadArgumentsAsync(dir, options);

            var wanted = expected.Select(a => a.Replace("{dir}/other.vol", path)).ToArray();
            var at = Array.IndexOf(arguments, wanted[0]);
            Assert.True(at >= 0, $"{wanted[0]} is missing: {string.Join(' ', arguments)}");
            Assert.Equal(wanted, arguments.Skip(at).Take(wanted.Length));
        }
        finally { Directory.Delete(dir, recursive: true); }
    }

    [Fact]
    public async Task DefaultHtmlOptions_AddNoArguments()
    {
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows)) return;

        var dir = Directory.CreateTempSubdirectory("ps-worker-args-").FullName;
        try
        {
            var arguments = await StartAndReadArgumentsAsync(dir, BaseOptions(dir));
            foreach (var p in Passed.Where(p => p.Option.StartsWith("Html.", StringComparison.Ordinal)))
                Assert.DoesNotContain(p.Arguments[0], arguments);
        }
        finally { Directory.Delete(dir, recursive: true); }
    }

    private static PageSpeedOptions BaseOptions(string dir)
    {
        var options = new PageSpeedOptions();
        options.Cache.VolumePath = Path.Combine(dir, "cache.vol");
        options.Worker.SocketPath = Path.Combine(dir, "w.sock");
        return options;
    }

    private static IEnumerable<string> OptionNames(Type type, string prefix)
    {
        foreach (var p in type.GetProperties(BindingFlags.Public | BindingFlags.Instance))
        {
            if (p.PropertyType.IsClass && p.PropertyType.Assembly == typeof(PageSpeedOptions).Assembly)
            {
                foreach (var name in OptionNames(p.PropertyType, prefix + p.Name + "."))
                    yield return name;
            }
            else
            {
                yield return prefix + p.Name;
            }
        }
    }

    private static void Set(object target, string option, object value)
    {
        var parts = option.Split('.');
        foreach (var part in parts[..^1])
            target = target.GetType().GetProperty(part)!.GetValue(target)!;
        target.GetType().GetProperty(parts[^1])!.SetValue(target, value);
    }

    /// <summary>Starts the worker host with a script that records its arguments.</summary>
    private static async Task<string[]> StartAndReadArgumentsAsync(
        string dir, PageSpeedOptions options)
    {
        var arguments = Path.Combine(dir, "arguments");
        var script = Path.Combine(dir, "worker.sh");
        File.WriteAllText(script,
            "#!/bin/sh\n"
            + $"printf '%s\\n' \"$@\" > '{arguments}.new'\n"
            + $"mv '{arguments}.new' '{arguments}'\n");
        File.SetUnixFileMode(script,
            UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);

        using var host = new WorkerProcessHost(
            Options.Create(options), new InternalWorkerEndpoint(),
            NullLogger<WorkerProcessHost>.Instance)
        {
            WorkerPathOverride = script,
        };
        await host.StartAsync(CancellationToken.None);
        var deadline = DateTime.UtcNow.AddSeconds(30);
        while (!File.Exists(arguments))
        {
            Assert.True(DateTime.UtcNow < deadline, "the worker was not started");
            await Task.Delay(25);
        }
        await host.StopAsync(CancellationToken.None);
        return File.ReadAllLines(arguments);
    }
}
