# in the container: each drawing with GTK's functions and with the layer's
gcc -O2 -Wall -Wno-unused-function -o drawbench drawbench.c $(pkg-config --cflags --libs gtk4 cairo) -lm || exit 1
for i in ${@:-0 4}; do OUT=/w/g$i.png ./drawbench drawing-$i.node 10; OUT=/w/l$i.png PAINTING=1 ./drawbench drawing-$i.node 10; done
