// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

namespace WeAmp.PageSpeed.AspNetCore.Internal;

/// <summary>
/// The word lists of <see cref="PageSpeedOptions.IgnoreClientDirectives"/> and
/// <see cref="WorkerOptions.BlockPurges"/>: <c>none</c>, <c>all</c>, or words
/// separated by commas. Letter case and white space around a word do not
/// matter. The worker and the nginx module read theirs in
/// <c>lib/cache/operator_policy.cc</c>.
/// </summary>
internal static class OperatorPolicy
{
    internal const string ReloadHtml = "reload-html";
    internal const string ReloadFiles = "reload-files";

    internal static readonly string[] ClientDirectiveWords = [ReloadHtml, ReloadFiles];
    internal static readonly string[] BlockPurgesWords = ["method", "console", "api", "whole"];

    /// <summary>What is wrong with a list, or null when it can be read.</summary>
    internal static string? Error(string? value, string[] words)
    {
        var entries = (value ?? "").Split(',', StringSplitOptions.TrimEntries);
        foreach (var entry in entries)
        {
            if (IsWord(entry, "none") || IsWord(entry, "all"))
            {
                if (entries.Length > 1)
                    return $"'{entry}' cannot be combined with other words.";
            }
            else if (!Array.Exists(words, word => IsWord(entry, word)))
            {
                return $"unknown word '{entry}'; use none, all, or a list of " +
                       $"{string.Join(",", words)}.";
            }
        }
        return null;
    }

    /// <summary>Whether a readable list names the word, or is <c>all</c>.</summary>
    internal static bool Lists(string value, string word)
    {
        foreach (var entry in value.Split(',', StringSplitOptions.TrimEntries))
        {
            if (IsWord(entry, word) || IsWord(entry, "all"))
                return true;
        }
        return false;
    }

    private static bool IsWord(string entry, string word) =>
        entry.Equals(word, StringComparison.OrdinalIgnoreCase);
}
