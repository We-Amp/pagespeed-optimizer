{{/*
Chart name (truncated).
*/}}
{{- define "pagespeed.name" -}}
{{- default .Chart.Name .Values.nameOverride | trunc 63 | trimSuffix "-" }}
{{- end }}

{{/*
Fully qualified app name.
*/}}
{{- define "pagespeed.fullname" -}}
{{- if .Values.fullnameOverride }}
{{- .Values.fullnameOverride | trunc 63 | trimSuffix "-" }}
{{- else }}
{{- $name := default .Chart.Name .Values.nameOverride }}
{{- if contains $name .Release.Name }}
{{- .Release.Name | trunc 63 | trimSuffix "-" }}
{{- else }}
{{- printf "%s-%s" .Release.Name $name | trunc 63 | trimSuffix "-" }}
{{- end }}
{{- end }}
{{- end }}

{{/*
Chart label.
*/}}
{{- define "pagespeed.chart" -}}
{{- printf "%s-%s" .Chart.Name .Chart.Version | replace "+" "_" | trunc 63 | trimSuffix "-" }}
{{- end }}

{{/*
Common labels.
*/}}
{{- define "pagespeed.labels" -}}
helm.sh/chart: {{ include "pagespeed.chart" . }}
{{ include "pagespeed.selectorLabels" . }}
{{- if .Chart.AppVersion }}
app.kubernetes.io/version: {{ .Chart.AppVersion | quote }}
{{- end }}
app.kubernetes.io/managed-by: {{ .Release.Service }}
{{- end }}

{{/*
Selector labels.
*/}}
{{- define "pagespeed.selectorLabels" -}}
app.kubernetes.io/name: {{ include "pagespeed.name" . }}
app.kubernetes.io/instance: {{ .Release.Name }}
{{- end }}

{{/*
Single image tag for BOTH the worker and nginx containers (lockstep).
The worker emits a content-hashed async-CSS loader path
(/pagespeed_static/async_css.<hash>.js) that nginx must serve byte-identically;
if the two run different builds the path 404s and pages render unstyled (FOUC).
So both images MUST share one tag. Source: .Values.image.tag, else the chart's
appVersion (single source of truth — bump it in Chart.yaml per release). The
legacy per-image worker.image.tag / nginx.image.tag keys are rejected loud — the
Helm analog of the compose ${PAGESPEED_VERSION:?} guard — so a split that would
cause a loader 404 / FOUC can't be set by accident.
*/}}
{{- define "pagespeed.imageTag" -}}
{{- if or (hasKey .Values.worker.image "tag") (hasKey .Values.nginx.image "tag") -}}
{{- fail "worker.image.tag / nginx.image.tag are removed: they allowed a worker/nginx version split (async-CSS loader 404 -> FOUC). Set a single top-level `image.tag` for both images, or leave it unset to track the chart appVersion." -}}
{{- end -}}
{{- .Values.image.tag | default .Chart.AppVersion -}}
{{- end }}

{{/*
Bytes in a Kubernetes quantity ("1536Mi", "2G", 1610612736), or nothing when it
is not one.
*/}}
{{- define "pagespeed.quantityBytes" -}}
{{- $text := toString . | trim -}}
{{- $number := regexFind "^[0-9]+(\\.[0-9]*)?([eE][+-]?[0-9]+)?" $text -}}
{{- $factors := dict "" 1 "k" 1e3 "M" 1e6 "G" 1e9 "T" 1e12 "P" 1e15 "Ki" 1024 "Mi" 1048576 "Gi" 1073741824 "Ti" 1099511627776 "Pi" 1125899906842624 -}}
{{- $unit := trimPrefix $number $text -}}
{{- if and $number (hasKey $factors $unit) -}}
{{- printf "%.0f" (mulf (float64 $number) (get $factors $unit)) -}}
{{- end -}}
{{- end }}

{{/*
Bytes in a size as the worker reads it (K, M and G count in steps of 1024, any
case), or nothing when it is not one.
*/}}
{{- define "pagespeed.workerSizeBytes" -}}
{{- $text := toString . | trim | lower -}}
{{- if regexMatch "^[0-9]+(b|[kmg]i?b?)?$" $text -}}
{{- $factors := dict "" 1 "b" 1 "k" 1024 "m" 1048576 "g" 1073741824 -}}
{{- $unit := regexFind "[bkmg]" $text -}}
{{- printf "%.0f" (mulf (float64 (regexFind "^[0-9]+" $text)) (get $factors $unit)) -}}
{{- end -}}
{{- end }}

{{/*
worker.cacheSize for the worker.  A number in a values file is a float to Helm
and has to be written out in full.  A cache that does not fit its volume is
refused: it fills up over time, and Kubernetes then evicts the pod.
*/}}
{{- define "pagespeed.cacheSize" -}}
{{- $size := .Values.worker.cacheSize -}}
{{- if kindIs "invalid" $size -}}
{{- $size = "" -}}
{{- else if kindIs "float64" $size -}}
{{- $size = printf "%.0f" $size -}}
{{- end -}}
{{- $limit := .Values.cache.sizeLimit -}}
{{- $sizeBytes := include "pagespeed.workerSizeBytes" $size -}}
{{- $limitBytes := include "pagespeed.quantityBytes" $limit -}}
{{- if and $sizeBytes $limitBytes -}}
{{- if and (gt (float64 $limitBytes) 0.0) (ge (float64 $sizeBytes) (float64 $limitBytes)) -}}
{{- fail (printf "worker.cacheSize (%v) must be smaller than cache.sizeLimit (%v): Kubernetes evicts the pod when the cache volume grows past its limit. Set cache.sizeLimit to at least 1.5 times worker.cacheSize, or lower worker.cacheSize." $size $limit) -}}
{{- end -}}
{{- end -}}
{{- $size -}}
{{- end }}

{{/*
nginx.htmlMaxAge for nginx, or nothing when it is not set.  A number in a values
file is a float to Helm and has to be written out in full.  The same check as in
docker/entrypoint-nginx.sh.
*/}}
{{- define "pagespeed.htmlMaxAge" -}}
{{- $age := .Values.nginx.htmlMaxAge -}}
{{- if kindIs "invalid" $age -}}
{{- $age = "" -}}
{{- else if and (kindIs "float64" $age) (eq $age (floor $age)) -}}
{{- $age = printf "%.0f" $age -}}
{{- end -}}
{{- $text := toString $age -}}
{{- if and (ne $text "") (not (regexMatch "^[0-9]{1,9}$" $text)) -}}
{{- fail (printf "nginx.htmlMaxAge (%v) must be a whole number of seconds (at most 9 digits), or empty" $age) -}}
{{- end -}}
{{- $text -}}
{{- end }}

{{/*
The host names of the site for nginx, separated by spaces, or nothing:
nginx.serverName, else the hosts of the Ingress when it is enabled.  The same
check as in docker/lib-nginx-conf.sh.
*/}}
{{- define "pagespeed.serverName" -}}
{{- $given := .Values.nginx.serverName -}}
{{- if kindIs "invalid" $given -}}
{{- $given = "" -}}
{{- end -}}
{{- if not (kindIs "string" $given) -}}
{{- fail "nginx.serverName must be a text: one host name, or several separated by spaces" -}}
{{- end -}}
{{- $source := "nginx.serverName" -}}
{{- if and (not (trim $given)) .Values.ingress.enabled -}}
{{- $source = "ingress.hosts (nginx.serverName is empty, so the names come from there)" -}}
{{- range .Values.ingress.hosts -}}
{{- $given = printf "%s %s" $given (default "" .host) -}}
{{- end -}}
{{- end -}}
{{- $names := list -}}
{{- range regexSplit "[\\s,]+" (trim $given) -1 -}}
{{- if . -}}
{{- if or (gt (len .) 253) (not (regexMatch "^(\\*(\\.[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?){2,}|[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?(\\.[A-Za-z0-9]([A-Za-z0-9-]{0,61}[A-Za-z0-9])?)*)$" .)) -}}
{{- fail (printf "%s: %q is not a host name; give names such as www.example.com or *.example.com, separated by spaces, without a scheme, port or path" $source .) -}}
{{- end -}}
{{- $names = append $names . -}}
{{- end -}}
{{- end -}}
{{- join " " (uniq $names) -}}
{{- end }}

{{/*
"true" when nginx.trustXForwardedProto is on, or nothing.
*/}}
{{- define "pagespeed.trustXForwardedProto" -}}
{{- $trust := .Values.nginx.trustXForwardedProto -}}
{{- if kindIs "bool" $trust -}}
{{- if $trust }}true{{ end -}}
{{- else if not (kindIs "invalid" $trust) -}}
{{- fail (printf "nginx.trustXForwardedProto (%v) must be true or false" $trust) -}}
{{- end -}}
{{- end }}
