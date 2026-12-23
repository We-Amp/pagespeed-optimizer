// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using Xunit;

namespace WeAmp.PageSpeed.Tests;

/// <summary>
/// What the agent setting becomes for each state of the settings file. The
/// tables are the behaviour of the nginx module: CheckSharedConfigText and
/// UpdateSharedConfig.
/// </summary>
public sealed class PublishedAgentSettingTests : IDisposable
{
    private readonly string _dir = Path.Combine(
        Path.GetTempPath(), $"ps_agent_setting_{Guid.NewGuid():N}");
    private readonly string _file;
    private readonly List<string> _warnings = new();
    private readonly List<string> _notes = new();
    private readonly PublishedAgentSetting _setting;
    private long _nowMs = 1_000_000;

    public PublishedAgentSettingTests()
    {
        Directory.CreateDirectory(_dir);
        _file = Path.Combine(_dir, "pagespeed-shared.conf");
        _setting = new PublishedAgentSetting(
            Path.Combine(_dir, "volume.dat"), _warnings.Add, _notes.Add, () => _nowMs);
    }

    public void Dispose() => Directory.Delete(_dir, recursive: true);

    private void Publish(string agent) => File.WriteAllText(
        _file, $"# Written by pagespeed-worker.\nversion=1\nagent_optimize_entitled={agent}\npid=1\n");

    // The setting at the next check.
    private int ReadNext()
    {
        _nowMs += 1000;
        return _setting.Read();
    }

    // Every file here says "on" or "off" somewhere; neither may count.
    public static TheoryData<string, string, string> UnusableFiles
    {
        get
        {
            var data = new TheoryData<string, string, string>
            {
                { "empty", "", "incomplete" },
                { "newer format, no setting", "version=2\n", "newer format" },
            };
            foreach (var agent in new[] { "true", "false" })
            {
                var key = $"agent_optimize_entitled={agent}";
                data.Add($"cut inside the setting, {agent}", $"version=1\n{key}", "incomplete");
                data.Add($"cut after the setting, {agent}", $"version=1\n{key}\nagent_opt", "incomplete");
                data.Add($"no version, {agent}", $"{key}\n", "incomplete");
                data.Add($"version without a number, {agent}", $"version=\n{key}\n", "incomplete");
                data.Add($"version with more than a number, {agent}", $"version=1x\n{key}\n", "incomplete");
                data.Add($"version zero, {agent}", $"version=0\n{key}\n", "incomplete");
                data.Add($"byte order mark, {agent}", $"\uFEFFversion=1\n{key}\n", "incomplete");
                data.Add($"zero byte, {agent}", $"version=1\n{key}\nsocket_path=\0\n", "incomplete");
                data.Add($"newer format, {agent}", $"version=2\n{key}\n", "newer format");
                data.Add($"newer format after the setting, {agent}", $"{key}\nversion=2\n", "newer format");
                data.Add($"impossible version, {agent}", $"version=99999999999\n{key}\n", "newer format");
                data.Add($"too large, {agent}", $"version=1\n{key}\n#{new string('x', 64 * 1024)}\n", "too large");
            }
            return data;
        }
    }

    [Theory]
    [MemberData(nameof(UnusableFiles))]
    public void AnUnusableFileKeepsTheLastSetting(string name, string text, string reason)
    {
        foreach (var (agent, expected) in new[] { ("true", 1), ("false", 0) })
        {
            _warnings.Clear();
            Publish(agent);
            Assert.Equal(expected, ReadNext());
            File.WriteAllText(_file, text);
            Assert.True(expected == ReadNext(), $"{name} after {agent}");
            Assert.Contains(reason, Assert.Single(_warnings));
        }
    }

    [Theory]
    [MemberData(nameof(UnusableFiles))]
    public void AnUnusableFileIsUnknownWithoutAnEarlierSetting(string name, string text, string reason)
    {
        File.WriteAllText(_file, text);
        Assert.True(PublishedAgentSetting.Unknown == ReadNext(), name);
        Assert.Contains(reason, Assert.Single(_warnings));
    }

    [Theory]
    [InlineData("version=1\nagent_optimize_entitled=true\n", 1)]
    [InlineData("version=1\r\nagent_optimize_entitled=true\r\n", 1)]
    [InlineData("agent_optimize_entitled=1\nversion=1\n", 1)]
    [InlineData("version=1\nagent_optimize_entitled=yes\n", 0)]
    [InlineData("version=1\n#agent_optimize_entitled=true\n", 0)]
    [InlineData("version=1\nother_key=\u00e9\n", 0)]
    public void AWholeFileCounts(string text, int expected)
    {
        File.WriteAllText(_file, text);
        Assert.Equal(expected, ReadNext());
        Assert.Empty(_warnings);
    }

    [Theory]
    [InlineData("true", 1)]
    [InlineData("false", 0)]
    public void AMissingFileKeepsTheLastSetting(string agent, int expected)
    {
        Publish(agent);
        Assert.Equal(expected, ReadNext());
        File.Delete(_file);
        Assert.Equal(expected, ReadNext());
        Assert.Contains("not there", Assert.Single(_warnings));
    }

    [Fact]
    public void AFileThatWasNeverThereIsOffAndNotReported()
    {
        Assert.Equal(0, ReadNext());
        Assert.Empty(_warnings);
        Publish("true");
        Assert.Equal(1, ReadNext());
        Assert.Empty(_notes);
    }

    [Fact]
    public void AFileThatCannotBeOpenedKeepsTheLastSetting()
    {
        Publish("true");
        Assert.Equal(1, ReadNext());
        // A directory in its place cannot be read as a file.
        File.Delete(_file);
        Directory.CreateDirectory(_file);
        Assert.Equal(1, ReadNext());
        Assert.Contains("cannot be read", Assert.Single(_warnings));
    }

    [Fact]
    public void TheFileIsReadAtMostOnceASecond()
    {
        Publish("true");
        Assert.Equal(1, _setting.Read());
        Publish("false");
        _nowMs += 999;
        Assert.Equal(1, _setting.Read());
        _nowMs += 1;
        Assert.Equal(0, _setting.Read());
    }

    [Fact]
    public void EachReasonIsReportedOnceUntilTheFileIsUsableAgain()
    {
        Publish("true");
        ReadNext();
        for (int i = 0; i < 3; i++)
        {
            File.WriteAllText(_file, "version=1");
            ReadNext();
            File.WriteAllText(_file, "version=2\n");
            ReadNext();
        }
        Assert.Equal(2, _warnings.Count);
        Assert.Empty(_notes);

        Publish("true");
        ReadNext();
        ReadNext();
        Assert.Single(_notes);

        File.WriteAllText(_file, "version=1");
        ReadNext();
        Assert.Equal(3, _warnings.Count);
    }
}
