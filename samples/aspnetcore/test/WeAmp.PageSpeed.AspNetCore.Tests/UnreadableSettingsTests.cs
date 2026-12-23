// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using Xunit;

namespace WeAmp.PageSpeed.AspNetCore.Tests;

/// <summary>
/// The worker's agent setting through the cache the middleware uses, while the
/// settings file beside the volume cannot be used.
/// </summary>
[Collection(WorkerSubprocessCollection.Name)]
public sealed class UnreadableSettingsTests : IDisposable
{
    private readonly string _dir = Path.Combine(
        Path.GetTempPath(), $"ps_settings_{Guid.NewGuid():N}");
    private readonly string _volume;
    private readonly string _file;
    private long _nowMs = 1_000_000;

    public UnreadableSettingsTests()
    {
        Directory.CreateDirectory(_dir);
        _volume = Path.Combine(_dir, "volume.dat");
        _file = Path.Combine(_dir, "pagespeed-shared.conf");
    }

    public void Dispose()
    {
        // A retired cache may still be closing.
        try { Directory.Delete(_dir, recursive: true); } catch { }
    }

    private IPageSpeedCache Open()
    {
        var options = new PageSpeedOptions();
        options.Cache.VolumePath = _volume;
        options.Cache.VolumeSizeBytes = 64 << 20;
        return PageSpeedServiceCollectionExtensions.OpenCache(
            options, loggerFactory: null, clockMs: () => Interlocked.Read(ref _nowMs));
    }

    private int ReadNext(IPageSpeedCache cache)
    {
        Interlocked.Add(ref _nowMs, 1000);
        return cache.ReadSharedConfigAgentEntitled();
    }

    private void Publish(string agent) =>
        File.WriteAllText(_file, $"version=1\nagent_optimize_entitled={agent}\n");

    [NativeLibFact]
    public void AnUnusableFileNeverTurnsTheSettingOn()
    {
        using var cache = Open();
        Assert.Equal(0, ReadNext(cache));
        Publish("false");
        Assert.Equal(0, ReadNext(cache));
        foreach (var text in new[]
                 {
                     "version=1\nagent_optimize_entitled=true\nagent_opt",
                     "agent_optimize_entitled=true\n",
                     "version=99999999999\nagent_optimize_entitled=true\n",
                     "version=1\nagent_optimize_entitled=true\nsocket_path=\0\n",
                 })
        {
            File.WriteAllText(_file, text);
            Assert.True(ReadNext(cache) == 0, text);
        }
        Publish("true");
        Assert.Equal(1, ReadNext(cache));
    }

    // A full purge makes the worker count up {VolumePath}.gen, and the
    // middleware opens a new cache.
    [NativeLibTheory]
    [InlineData("true", 1, false)]
    [InlineData("true", 1, true)]
    [InlineData("false", 0, false)]
    [InlineData("false", 0, true)]
    public void AFullPurgeKeepsTheLastSetting(string agent, int expected, bool missing)
    {
        using var cache = Open();
        Publish(agent);
        Assert.Equal(expected, ReadNext(cache));

        if (missing) File.Delete(_file);
        else File.WriteAllText(_file, "version=1\nagent_opt");
        File.WriteAllText(_volume + ".gen", "1\n");
        Assert.Equal(expected, ReadNext(cache));
        Assert.Equal(expected, ReadNext(cache));
        Assert.Equal(1UL, Assert.IsType<Internal.GenerationAwarePageSpeedCache>(cache)
            .CurrentGeneration);
    }
}
