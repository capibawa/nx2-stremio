# pretend.sh: the pretend server's certificates and the copy of Stremio's core that trusts them, for runs on a PC
set -eE -o pipefail; cd "$(dirname "$0")/.."
unzip -p apk/tv.apk lib/arm64-v8a/libstremio_core_kotlin.so > gxw/core.so
python3 test/testca.py gxw/core.so gxw/testcore.so; python3 test/chain.py
curl --retry 5 -sSfL -o mock/cinemeta.json https://v3-cinemeta.strem.io/manifest.json
