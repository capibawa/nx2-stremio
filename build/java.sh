# java.sh: after a change of the layer's Java: compiles it (atlb/b), then the C code (layer.py), which includes headers made from the Java
cd /tmp/w; bash build/java/missing.sh || exit 1; bash build/java/loop.sh > jcloop.log 2>&1 || { tail jcloop.log; exit 1; }; grep -a 'other [1-9]' jcloop.log; bash build/java/build.sh stubsrc > b.log 2>&1 || { tail -20 b.log; exit 1; }
for f in atlb/h/*; do b=$(basename $f); cmp -s $f atlsrc/src/api-impl-jni/generated_headers/$b || { echo hdr $b; cp $f atlsrc/src/api-impl-jni/generated_headers/; }; done
ln -sfn ../atlsrc/src atlb/src; ln -sfn ../gxsrc/gx atlb/gx; python3 -I build/layer.py
