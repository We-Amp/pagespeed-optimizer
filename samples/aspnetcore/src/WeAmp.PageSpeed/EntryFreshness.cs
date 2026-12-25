// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Runtime.InteropServices;
using WeAmp.PageSpeed.Native;

namespace WeAmp.PageSpeed;

/// <summary>
/// What a stored entry, or a response about to be stored, says about its
/// lifetime. The three defaults apply only when the origin stated none.
/// </summary>
public readonly record struct FreshnessQuery(
    PageSpeedContentType ContentType,
    ushort OriginCcFlags,
    uint OriginMaxAge,
    uint OriginSMaxage,
    uint CacheInsertedAt,
    uint NowSeconds,
    uint HtmlMaxAge,
    uint CssMaxAge,
    uint ImageMaxAge);

/// <summary>
/// Whether an entry may be used without asking the application.
/// <paramref name="ExpiredByAge"/>: it had a lifetime, which is over.
/// <paramref name="EffectiveMaxAge"/>: that lifetime in seconds.
/// </summary>
public readonly record struct EntryFreshness(
    bool Fresh, bool ExpiredByAge, uint EffectiveMaxAge)
{
    /// <summary>
    /// Evaluates the entry with the library's own rules (RFC 9111), as a
    /// shared cache: the entry goes to every visitor.
    /// </summary>
    public static EntryFreshness Evaluate(in FreshnessQuery query)
    {
        var config = new NativeFreshnessConfig();
        NativePageSpeed.FreshnessConfigInitSized(
            ref config, (nuint)Marshal.SizeOf<NativeFreshnessConfig>());
        config.HtmlMaxAge = query.HtmlMaxAge;
        config.CssMaxAge = query.CssMaxAge;
        config.ImageMaxAge = query.ImageMaxAge;
        var input = new NativeFreshnessInput
        {
            StructSize = (nuint)Marshal.SizeOf<NativeFreshnessInput>(),
            NowSeconds = query.NowSeconds,
            CacheInsertedAt = query.CacheInsertedAt,
            OriginMaxAge = query.OriginMaxAge,
            OriginSMaxage = query.OriginSMaxage,
            ContentType = (int)query.ContentType,
            OriginCcFlags = query.OriginCcFlags,
        };
        var result = new NativeFreshnessResult
        {
            StructSize = (nuint)Marshal.SizeOf<NativeFreshnessResult>(),
        };
        NativeCheck.ThrowOnError(
            NativePageSpeed.EvaluateFreshness(ref input, ref config, ref result));
        return new(result.Verdict == 0, result.ExpiredByAge != 0, result.EffectiveMaxAge);
    }
}

/// <summary>What an HTML page itself says about being shared.</summary>
public enum HtmlPageVerdict
{
    /// <summary>Nothing against it.</summary>
    Shareable = 0,

    /// <summary>
    /// It carries a form token, or a login or checkout form. Shared only when
    /// the application itself stated a lifetime.
    /// </summary>
    Personalised = 1,

    /// <summary>
    /// It was made for one response (a Content-Security-Policy nonce in a
    /// meta element), or it could not be read far enough to tell.
    /// </summary>
    NotShareable = 2,
}

internal static class HtmlPageCheck
{
    private const int ModeServeCachedHtml = 3;
    private const ulong MaxBodyBytes = 16UL * 1024 * 1024;

    // The page is judged by the library's store policy. The lifetime and the
    // headers are judged elsewhere, so the policy gets a request and headers
    // it has nothing against: what it then refuses, it refuses for the page.
    private static readonly string[] Names = { "Content-Type", "Cache-Control" };
    private static readonly string[] Values = { "text/html", "max-age=60" };

    public static HtmlPageVerdict Classify(ReadOnlySpan<byte> html)
    {
        using var names = new PinnedStringArray(Names);
        using var values = new PinnedStringArray(Values);
        Span<byte> detail = stackalloc byte[160];
        int action = NativePageSpeed.HtmlStoreClassify(
            ModeServeCachedHtml, "GET", "/", requestFlags: 0, status: 200,
            names.Pointer, values.Pointer, (nuint)Names.Length,
            (ulong)html.Length, bodyComplete: 1, html, (nuint)html.Length, MaxBodyBytes,
            nowSeconds: 1, out int reason, out _, out _, out _, out _,
            detail, (nuint)detail.Length, out _);
        if (action is 1 or 2) return HtmlPageVerdict.Shareable;
        return NativePageSpeed.HtmlStoreReasonName(reason) == "personalisation_signal"
            ? HtmlPageVerdict.Personalised
            : HtmlPageVerdict.NotShareable;
    }
}
