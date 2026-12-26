# pretend.sh: out/test/server/: the pretend server's certificates and the copy of Stremio's core that trusts them, for runs on a PC
set -eE -o pipefail; D=out/test/server; mkdir -p $D
unzip -p out/downloads/stremio.apk lib/arm64-v8a/libstremio_core_kotlin.so > $D/core.so
python3 test/testca.py $D/core.so $D/testcore.so; python3 test/chain.py
curl --retry 5 -sSfL -o $D/cinemeta.json https://v3-cinemeta.strem.io/manifest.json
