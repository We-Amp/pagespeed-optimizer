// SPDX-License-Identifier: Apache-2.0
// Copyright (c) 2026 We-Amp B.V.

using System.Globalization;

namespace WeAmp.PageSpeed.AspNetCore.Internal;

/// <summary>
/// The worker's command-line arguments for <see cref="HtmlProcessingOptions"/>.
/// The worker optimizes a stored page once more, with its own settings, so a
/// switch it is not told about holds for the first answer only.
/// </summary>
internal static class WorkerHtmlArguments
{
    /// <summary>
    /// The arguments for the options that differ from their defaults. The
    /// worker has the same defaults, and an argument for each of them would
    /// override what an operator set in the worker's settings file.
    /// </summary>
    public static IEnumerable<string> For(HtmlProcessingOptions html)
    {
        var defaults = new HtmlProcessingOptions();
        if (html.EnableImageDimensions) yield return "--enable-image-dimensions";
        if (!html.EnableLazyLoad) yield return "--no-lazy-load-images";
        if (!html.EnableLcpPreload) yield return "--no-lcp-preload";
        if (!html.EnablePreconnect) yield return "--no-preconnect-injection";
        if (html.MaxHtmlSizeBytes > 0 && html.MaxHtmlSizeBytes != defaults.MaxHtmlSizeBytes)
        {
            yield return "--max-html-size";
            yield return html.MaxHtmlSizeBytes.ToString(CultureInfo.InvariantCulture);
        }
        if (html.MaxCssSizeBytes > 0 && html.MaxCssSizeBytes != defaults.MaxCssSizeBytes)
        {
            yield return "--max-css-size";
            yield return html.MaxCssSizeBytes.ToString(CultureInfo.InvariantCulture);
        }
    }
}
