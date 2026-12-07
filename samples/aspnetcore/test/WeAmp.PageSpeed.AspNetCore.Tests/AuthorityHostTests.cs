// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2024-2026 We-Amp B.V.

using System.Text;
using WeAmp.PageSpeed.AspNetCore.Internal;
using Xunit;

namespace WeAmp.PageSpeed.AspNetCore.Tests;

/// <summary>
/// The .NET mirror of the authority allowlist decides every shared vector
/// (test/data/authority_host/authority-host-vectors.txt) the way the C++
/// original does.
/// </summary>
public sealed class AuthorityHostTests
{
    private sealed record Vector(bool Accept, string Host, int Line);

    private static string VectorPath() =>
        Path.Combine(AppContext.BaseDirectory, "TestFixtures",
            "authority-host-vectors.txt");

    // The file is bytes; a byte below 0x80 is that ASCII character, any
    // other byte the Latin-1 character of the same value (outside ASCII, so
    // refused by both sides).
    private static string Unquote(string quoted, int line)
    {
        Assert.True(quoted.Length >= 2 && quoted[0] == '"' && quoted[^1] == '"',
            $"malformed vector line {line}");
        var inner = quoted[1..^1];
        var sb = new StringBuilder();
        for (var i = 0; i < inner.Length; ++i)
        {
            var c = inner[i];
            Assert.True(c != '"', $"malformed vector line {line}");
            if (c != '\\')
            {
                sb.Append(c);
                continue;
            }
            Assert.True(++i < inner.Length, $"malformed vector line {line}");
            switch (inner[i])
            {
                case '\\': sb.Append('\\'); break;
                case '"': sb.Append('"'); break;
                case 't': sb.Append('\t'); break;
                case 'r': sb.Append('\r'); break;
                case 'n': sb.Append('\n'); break;
                case '0': sb.Append('\0'); break;
                case 'x':
                    Assert.True(i + 2 < inner.Length, $"malformed vector line {line}");
                    sb.Append((char)Convert.ToByte(inner.Substring(i + 1, 2), 16));
                    i += 2;
                    break;
                default:
                    Assert.Fail($"malformed vector line {line}");
                    break;
            }
        }
        return sb.ToString();
    }

    private static List<Vector> ReadVectors()
    {
        var path = VectorPath();
        Assert.True(File.Exists(path), $"shared vector file missing: {path}");
        var bytes = File.ReadAllBytes(path);
        var text = Encoding.Latin1.GetString(bytes);
        var vectors = new List<Vector>();
        var lineNo = 0;
        foreach (var raw in text.Split('\n'))
        {
            ++lineNo;
            if (raw.Length == 0 || raw[0] == '#') continue;
            if (raw.StartsWith("accept ", StringComparison.Ordinal))
            {
                vectors.Add(new Vector(true, Unquote(raw[7..], lineNo), lineNo));
            }
            else if (raw.StartsWith("refuse ", StringComparison.Ordinal))
            {
                vectors.Add(new Vector(false, Unquote(raw[7..], lineNo), lineNo));
            }
            else
            {
                Assert.Fail($"malformed vector line {lineNo}");
            }
        }
        return vectors;
    }

    [Fact]
    public void SharedVectorsDecideAsTheNativeAllowlist()
    {
        var vectors = ReadVectors();
        Assert.True(vectors.Count >= 60, $"only {vectors.Count} vectors read");
        Assert.Contains(vectors, v => v.Accept);
        Assert.Contains(vectors, v => !v.Accept);
        foreach (var v in vectors)
        {
            Assert.True(AuthorityHost.IsAuthority(v.Host) == v.Accept,
                $"line {v.Line}: expected {(v.Accept ? "accept" : "refuse")}");
        }
    }

    [Fact]
    public void NullIsNotAnAuthority()
    {
        Assert.False(AuthorityHost.IsAuthority(null));
    }

    // UTF-16 characters outside ASCII, which the byte-oriented original never
    // sees as such: refused too.
    [Theory]
    [InlineData("bä.example")]
    [InlineData("İ.example")]
    [InlineData("a．b")]
    [InlineData("😀.example")]
    public void NonAsciiIsRefused(string host)
    {
        Assert.False(AuthorityHost.IsAuthority(host));
    }
}
