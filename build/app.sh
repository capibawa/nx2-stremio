# app.sh: Stremio's app, apk/tv.apk, in the version that the console fetches, too (image/app)
set -e; cd "$(dirname "$0")/.."; mkdir -p apk; read -r url size sum < image/app
curl --retry 5 -sSfL -o apk/tv.part $url; echo "$sum  apk/tv.part" | sha256sum -c; mv apk/tv.part apk/tv.apk
