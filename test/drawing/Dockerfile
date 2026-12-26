FROM alpine:edge
RUN sed -i 's/dl-cdn/cdn/' /etc/apk/repositories; apk add --no-cache gtk4.0-dev cairo-dev gcc musl-dev pkgconf perf font-dejavu cairo-dbg gtk4.0-dbg pixman-dbg 2>/dev/null || apk add --no-cache gtk4.0-dev gcc musl-dev pkgconf perf
