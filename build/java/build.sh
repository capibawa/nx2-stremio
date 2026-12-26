# java/build.sh [JAVA]: the layer's jars (atlb/b) and the headers for its C code (atlb/h) from atlsrc, with the Java in the folder JAVA in place of its own
set -e
cd /tmp/w; rm -rf atlgen; cp -a atlsrc atlgen
[ -z "$1" ] || { rm -rf atlgen/src/api-impl; cp -a $1 atlgen/src/api-impl; }
find atlgen/src/api-impl -name "*.java" -exec touch {} +
docker run --rm -v /tmp/w/atlgen:/src:ro -v /tmp/w/atlb:/bb -v /tmp/w/build/java/in-container.sh:/b.sh:ro atl-build sh /b.sh
