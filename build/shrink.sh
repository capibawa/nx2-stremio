# shrink.sh: out/java/core.jar: of Java's core library (corejava.sh) what Stremio's app, the Android layer and the library itself can reach, which is half. R8 finds
# that out from their code; named.py and rules.pro name what is reached in other ways
set -eE -o pipefail; O=$PWD/out/java D=$PWD/out/downloads T=/tmp/shrink; export JAVA_HOME=/usr/lib/jvm/java-17-openjdk; mkdir -p $O $T/new
C=$PWD/out/corejava/classes.jar LAYER="$PWD/out/layer/b/api-impl.jar $PWD/out/layer/b/ghax.jar" APP=$D/stremio.apk
r8() { java -Xmx3g -cp $D/r8.jar com.android.tools.r8."$@"; }
trace() { r8 tracereferences.TraceReferences --keep-rules --map-diagnostics:MissingDefinitionsDiagnostic error none --target $C "$@"; }
trace --lib $C $(printf -- '--source %s ' $LAYER) --output $T/layer.pro
trace --lib $C $(printf -- '--lib %s ' $LAYER) --source $APP --output $T/app.pro
python3 -I build/shrink/named.py $C $APP $LAYER out/corejava/core.jar out/art/lib*.so out/art/dex2oat out/wolfssl/libwolfssljni.so out/layer/b/{libtranslation_layer_main.so,libandroid.so.0,android-translation-layer} > $T/named.pro
r8 R8 --release --min-api 26 --android-platform-build --pg-conf build/shrink/rules.pro --pg-conf $T/layer.pro --pg-conf $T/app.pro --pg-conf $T/named.pro --output $T/new $C
cp out/corejava/core.jar $T/core.jar; touch -d @1767225600 $T/new/classes.dex; zip -q -X -j $T/core.jar $T/new/classes.dex
# the same as before: what is made of it needs no change
cmp -s $T/core.jar $O/core.jar || cp $T/core.jar $O/core.jar; wc -l $T/*.pro; ls -l $O/core.jar $T/new
