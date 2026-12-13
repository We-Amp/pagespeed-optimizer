// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

using System.Diagnostics.CodeAnalysis;

namespace WeAmp.PageSpeed.AspNetCore.Internal;

/// <summary>
/// Whether a host name, written after <c>scheme://</c>, is exactly the
/// authority of the URL it starts. The .NET mirror of
/// <c>HostnameIsAuthority</c> in <c>lib/base/authority_host.h</c>, and it must
/// decide every input the same way: both are tested against the shared
/// vectors in <c>test/data/authority_host/authority-host-vectors.txt</c>.
/// </summary>
/// <remarks>
/// A syntactic allowlist, not a host name validator:
/// <list type="bullet">
///   <item>a registered name: one or more of <c>A-Z a-z 0-9 - . _</c></item>
///   <item>or a bracketed IP literal: <c>[</c>, then hex digits, <c>:</c> and
///   <c>.</c>, then <c>]</c></item>
///   <item>then, optionally, <c>:</c> and one to five digits (the port).</item>
/// </list>
/// Every other character is refused, including NUL, every control
/// character, and every character outside ASCII. An empty string is not an
/// authority.
/// </remarks>
internal static class AuthorityHost
{
    public static bool IsAuthority([NotNullWhen(true)] string? hostname)
    {
        if (string.IsNullOrEmpty(hostname)) return false;
        var i = 0;
        if (hostname[0] == '[')
        {
            i = 1;
            while (i < hostname.Length && IsIpLiteralChar(hostname[i])) ++i;
            if (i == 1 || i >= hostname.Length || hostname[i] != ']') return false;
            ++i;
        }
        else
        {
            while (i < hostname.Length && IsRegNameChar(hostname[i])) ++i;
            if (i == 0) return false;
        }
        if (i == hostname.Length) return true;
        if (hostname[i] != ':') return false;
        var portLength = hostname.Length - i - 1;
        if (portLength == 0 || portLength > 5) return false;
        for (var j = i + 1; j < hostname.Length; ++j)
        {
            if (!IsDigit(hostname[j])) return false;
        }
        return true;
    }

    private static bool IsAlpha(char c) => c is (>= 'a' and <= 'z') or (>= 'A' and <= 'Z');

    private static bool IsDigit(char c) => c is >= '0' and <= '9';

    private static bool IsHexDigit(char c) =>
        IsDigit(c) || c is (>= 'a' and <= 'f') or (>= 'A' and <= 'F');

    private static bool IsRegNameChar(char c) =>
        IsAlpha(c) || IsDigit(c) || c == '-' || c == '.' || c == '_';

    private static bool IsIpLiteralChar(char c) => IsHexDigit(c) || c == ':' || c == '.';
}
