# cmp.sh [N...]: each drawing with GTK's functions and with the layer's, in the container of this folder's Dockerfile, with a folder as /w that has the files of
# this one, painting.c of the layer, and drawings: drawing-N.node, which F12 saves in a layer with recorder.patch
gcc -O2 -Wall -Wno-unused-function -o drawbench drawbench.c $(pkg-config --cflags --libs gtk4 cairo) -lm || exit 1
for i in ${@:-0 4}; do OUT=/w/g$i.png ./drawbench drawing-$i.node 10; OUT=/w/l$i.png PAINTING=1 ./drawbench drawing-$i.node 10; done
