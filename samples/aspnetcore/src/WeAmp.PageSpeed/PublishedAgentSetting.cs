// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Globalization;
using System.Text;

namespace WeAmp.PageSpeed;

/// <summary>
/// The worker's agent-optimization setting, read from the settings file the
/// worker publishes beside the volume and kept while that file cannot be used.
/// </summary>
/// <remarks>
/// <para>The same rules as the nginx module (ReadSharedConfigText in
/// src/worker/shared_config.cc, UpdateSharedConfig in
/// src/nginx/ngx_pagespeed_module.cc): the file is read at most once a second,
/// it is checked as a whole before anything in it counts, and one that cannot
/// be used changes nothing. The native library is not asked: it answers from
/// a file that was cut off, and answers "off" for one it could not read.</para>
///
/// <para>Two things differ from nginx on purpose. A file that is there but was
/// never usable makes the setting unknown, where nginx uses its defaults: a
/// shared cache then still gets the full <c>Vary</c> header. And a file that
/// was never there is not logged, because the application may start the worker
/// itself, so every first start would warn.</para>
///
/// <para>One instance outlives the cache it belongs to, so that a full purge,
/// which opens a new cache, does not forget the setting.</para>
/// </remarks>
internal sealed class PublishedAgentSetting
{
    /// <summary>
    /// The file cannot be used and no earlier setting is known. Callers take it
    /// as "on" for the <c>Vary</c> header, where that is the safe side, and as
    /// "off" for everything else.
    /// </summary>
    public const int Unknown = -1;

    // The format this version reads, and the size limit, of
    // src/worker/shared_config.{h,cc}.
    private const int FormatVersion = 1;
    private const int MaxFileSize = 64 * 1024;
    private const long CheckIntervalMs = 1000;

    private enum Problem
    {
        None,
        Missing,
        Unreadable,
        TooLarge,
        Incomplete,
        NewerFormat,
    }

    private readonly string _path;
    private readonly Action<string>? _logWarning;
    private readonly Action<string>? _logInformation;
    private readonly Func<long> _clockMs;
    private readonly object _readLock = new();
    private readonly HashSet<Problem> _logged = new(); // under _readLock
    private bool _known; // under _readLock: _setting comes from a usable file
    private long _nextCheckMs;
    private volatile bool _checked;
    private volatile int _setting;

    /// <param name="volumePath">The cache volume the file lies beside.</param>
    /// <param name="logWarning">
    /// Gets one message per reason why the file cannot be used, until it can.
    /// </param>
    /// <param name="logInformation">Gets one message when it can again.</param>
    /// <param name="clockMs">Monotonic milliseconds; tests substitute it.</param>
    public PublishedAgentSetting(
        string volumePath,
        Action<string>? logWarning = null,
        Action<string>? logInformation = null,
        Func<long>? clockMs = null)
    {
        _path = Path.Combine(
            Path.GetDirectoryName(volumePath) ?? "", "pagespeed-shared.conf");
        _logWarning = logWarning;
        _logInformation = logInformation;
        _clockMs = clockMs ?? (() => Environment.TickCount64);
    }

    /// <summary>
    /// 1 on, 0 off, or <see cref="Unknown"/>. A file that was never there is
    /// "off": no worker has published a setting yet.
    /// </summary>
    public int Read()
    {
        if (!_checked)
        {
            // Nobody has an answer yet, so everybody waits for the first one.
            lock (_readLock)
            {
                if (!_checked) Check();
            }
        }
        else if (_clockMs() >= Volatile.Read(ref _nextCheckMs)
                 && Monitor.TryEnter(_readLock))
        {
            try
            {
                if (_clockMs() >= _nextCheckMs) Check();
            }
            finally
            {
                Monitor.Exit(_readLock);
            }
        }
        return _setting;
    }

    private void Check()
    {
        var problem = ReadFile(out int setting);
        if (problem == Problem.None)
        {
            _setting = setting;
            _known = true;
            if (_logged.Count > 0)
            {
                _logged.Clear();
                _logInformation?.Invoke(
                    $"PageSpeed can use the worker's settings file {_path} again");
            }
        }
        else if (!_known)
        {
            _setting = problem == Problem.Missing ? 0 : Unknown;
        }
        // A file that was never there is the wait for the worker.
        if (problem != Problem.None && (_known || problem != Problem.Missing)
            && _logged.Add(problem))
        {
            _logWarning?.Invoke(
                $"PageSpeed cannot use the worker's settings file {_path}: "
                + Describe(problem)
                + (_known
                    ? "; keeping the setting read before"
                    : "; the worker's agent optimization setting is not known")
                + ", and reading it again every second");
        }
        Volatile.Write(ref _nextCheckMs, _clockMs() + CheckIntervalMs);
        _checked = true;
    }

    private static string Describe(Problem problem) => problem switch
    {
        Problem.Missing => "the file is not there",
        Problem.Unreadable => "it cannot be read",
        Problem.TooLarge => "it is too large to be one",
        Problem.Incomplete => "it is incomplete or damaged",
        Problem.NewerFormat =>
            "it was written by a worker with a newer format; update the "
            + "packages and the worker to the same release",
        _ => "unknown",
    };

    private Problem ReadFile(out int setting)
    {
        setting = 0;
        try
        {
            // Shares everything, so that the worker can replace the file
            // meanwhile.
            using var file = new FileStream(
                _path, FileMode.Open, FileAccess.Read,
                FileShare.ReadWrite | FileShare.Delete);
            if (file.Length > MaxFileSize) return Problem.TooLarge;
            // Byte for byte: the keys are ASCII, and a byte order mark is part
            // of the first line.
            using var reader = new StreamReader(
                file, Encoding.Latin1, detectEncodingFromByteOrderMarks: false);
            return Parse(reader.ReadToEnd(), out setting);
        }
        catch (Exception ex) when (ex is FileNotFoundException or DirectoryNotFoundException)
        {
            return Problem.Missing;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            return Problem.Unreadable;
        }
    }

    private static Problem Parse(string text, out int setting)
    {
        const string versionKey = "version=";
        const string agentKey = "agent_optimize_entitled=";
        setting = 0;
        if (!text.EndsWith('\n') || text.Contains('\0')) return Problem.Incomplete;
        int version = 0;
        int agent = 0;
        foreach (var raw in text.Split('\n'))
        {
            var line = raw.EndsWith('\r') ? raw[..^1] : raw;
            if (line.StartsWith(versionKey, StringComparison.Ordinal))
            {
                var digits = line[versionKey.Length..];
                if (digits.Length == 0 || !digits.All(char.IsAsciiDigit))
                    return Problem.Incomplete;
                // Only digits, so what does not parse is too large a number.
                if (!int.TryParse(digits, NumberStyles.None,
                        CultureInfo.InvariantCulture, out version)
                    || version > FormatVersion)
                {
                    return Problem.NewerFormat;
                }
            }
            else if (line.StartsWith(agentKey, StringComparison.Ordinal))
            {
                agent = line[agentKey.Length..] is "true" or "1" ? 1 : 0;
            }
        }
        if (version == 0) return Problem.Incomplete;
        setting = agent;
        return Problem.None;
    }
}
