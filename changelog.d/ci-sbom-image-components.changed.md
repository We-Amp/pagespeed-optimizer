Changed: the published SBOM now also lists the nginx modules the container images
build from source (ngx_brotli with its bundled brotli, and ngx_http_geoip2_module)
and the Rust standard library linked into the daemon, so a vulnerability scan of
the SBOM covers them. THIRD-PARTY-NOTICES adds the geoip2 module.
