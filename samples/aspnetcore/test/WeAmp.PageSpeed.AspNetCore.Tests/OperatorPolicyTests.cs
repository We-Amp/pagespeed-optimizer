// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Runtime.InteropServices;
using Microsoft.Extensions.Configuration;
using Microsoft.Extensions.Logging.Abstractions;
using Microsoft.Extensions.Options;
using WeAmp.PageSpeed.AspNetCore.Internal;
using Xunit;

namespace WeAmp.PageSpeed.AspNetCore.Tests;

/// <summary>
/// <see cref="PageSpeedOptions.IgnoreClientDirectives"/> and
/// <see cref="WorkerOptions.BlockPurges"/>: which values are accepted, and that
/// the worker this package starts is given the second. What the first does to
/// a request is tested in <see cref="MiddlewareTests"/>.
/// </summary>
public class OperatorPolicyTests
{
    private static ValidateOptionsResult Validate(PageSpeedOptions options)
    {
        options.Cache.VolumePath = "/tmp/unused.vol";
        return new PageSpeedOptionsValidator().Validate(null, options);
    }

    [Fact]
    public void TheDefaultsChangeNothing()
    {
        var options = new PageSpeedOptions();
        Assert.Equal("none", options.IgnoreClientDirectives);
        Assert.Equal("none", options.Worker.BlockPurges);
        Assert.True(Validate(options).Succeeded);
    }

    [Theory]
    [InlineData("none", true)]
    [InlineData("all", true)]
    [InlineData("reload-html", true)]
    [InlineData(" Reload-Files , reload-html ", true)]
    [InlineData("no-transform", false)] // not a word of this package
    [InlineData("reload", false)]
    [InlineData("", false)]
    [InlineData("reload-html,", false)]
    [InlineData("none,reload-html", false)]
    public void IgnoreClientDirectives_IsValidated(string value, bool valid)
    {
        var result = Validate(new PageSpeedOptions { IgnoreClientDirectives = value });
        Assert.Equal(valid, result.Succeeded);
        if (!valid) Assert.Contains("IgnoreClientDirectives: ", result.FailureMessage);
    }

    [Theory]
    [InlineData("none", true)]
    [InlineData("ALL", true)]
    [InlineData("method,console,api,whole", true)]
    [InlineData("whole", true)]
    [InlineData("apis", false)]
    [InlineData("", false)]
    [InlineData("all,api", false)]
    public void BlockPurges_IsValidated(string value, bool valid)
    {
        var options = new PageSpeedOptions();
        options.Worker.BlockPurges = value;
        var result = Validate(options);
        Assert.Equal(valid, result.Succeeded);
        if (!valid) Assert.Contains("Worker.BlockPurges: ", result.FailureMessage);
    }

    [Fact]
    public void BothBindFromConfiguration()
    {
        var options = new ConfigurationBuilder()
            .AddInMemoryCollection(new Dictionary<string, string?>
            {
                ["PageSpeed:IgnoreClientDirectives"] = "reload-html",
                ["PageSpeed:Worker:BlockPurges"] = "whole",
            })
            .Build().GetSection("PageSpeed").Get<PageSpeedOptions>()!;
        Assert.Equal("reload-html", options.IgnoreClientDirectives);
        Assert.Equal("whole", options.Worker.BlockPurges);
    }

    [Theory]
    [InlineData("none", null)]
    [InlineData("all", "all")]
    [InlineData("api, whole", "api, whole")]
    public async Task BlockPurges_IsPassedToTheWorker(string value, string? passed)
    {
        if (RuntimeInformation.IsOSPlatform(OSPlatform.Windows)) return;

        var dir = Directory.CreateTempSubdirectory("ps-block-purges-").FullName;
        try
        {
            var arguments = Path.Combine(dir, "arguments");
            var script = Path.Combine(dir, "worker.sh");
            File.WriteAllText(script,
                "#!/bin/sh\n"
                + $"printf '%s\\n' \"$@\" > '{arguments}.new'\n"
                + $"mv '{arguments}.new' '{arguments}'\n");
            File.SetUnixFileMode(script,
                UnixFileMode.UserRead | UnixFileMode.UserWrite | UnixFileMode.UserExecute);

            var options = new PageSpeedOptions();
            options.Cache.VolumePath = Path.Combine(dir, "cache.vol");
            options.Worker.SocketPath = Path.Combine(dir, "w.sock");
            options.Worker.BlockPurges = value;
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

            var lines = File.ReadAllLines(arguments);
            var flag = Array.IndexOf(lines, "--block-purges");
            if (passed == null)
                Assert.Equal(-1, flag);
            else
                Assert.Equal(passed, lines[flag + 1]);
        }
        finally { Directory.Delete(dir, recursive: true); }
    }
}
