# java/build.sh [JAVA]: the layer's jars (atlb/b) and the headers for its C code (atlb/h) from atlsrc, with the Java in the folder JAVA in place of its own
set -e
cd "$(dirname "$0")/../.."; TOP=$PWD; rm -rf atlgen; cp -a atlsrc atlgen
[ -z "$1" ] || { rm -rf atlgen/src/api-impl; cp -a $1 atlgen/src/api-impl; }
find atlgen/src/api-impl -name "*.java" -exec touch {} +
docker run --rm $STOP -v $TOP/atlgen:/src:ro -v $TOP/atlb:/bb -v $TOP/build/java/in-container.sh:/b.sh:ro atl-build sh /b.sh
