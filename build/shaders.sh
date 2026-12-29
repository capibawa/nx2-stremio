# shaders.sh: projects/chromium-nx/gx/shaders for gx/draw.c, as Vulkan takes them: out/shaders/NAME.inc, numbers for C
set -eE -o pipefail; D=/arm64/dev; mkdir -p out/shaders
make() { $D/lib/ld-musl-aarch64.so.1 --library-path $D/usr/lib:$D/lib $D/usr/bin/glslc --target-env=vulkan1.3 -O -mfmt=num -o out/shaders/$1.inc "${@:3}" projects/chromium-nx/gx/shaders/$2; }   # NAME SOURCE ARGUMENTS
make window.vert window.vert; make window.frag window.frag
make film.vert film.vert; make film.vert.hdr film.vert -DHDR
make film.frag film.frag; make film.frag.hdr film.frag -DHDR; make film.frag.dovi film.frag -DDOVI; make film.frag.dovi.hdr film.frag -DDOVI -DHDR
