# run.sh: the start screen (gx/overlay.c, and its part of gx/nx/start.c) with each line of texts.txt, "how much|buttons|text": out/test/start/s0.ppm, s1.ppm ...
O=out/test/start G=projects/chromium-nx/gx; mkdir -p $O; : > $O/no-disk
sed -n '/^\/\* What the start screen says: /,/^\/\* In the place of the log/p' $G/nx/start.c | sed '$d' > $O/host.inc
gcc -O2 -g -Wall -fsanitize=address,undefined -Itest/start -I$O -I$G -I/usr/include/freetype2 -DEMPTY_DISK=\"$O/no-disk\" -DSTART_FONT_MEDIUM=\"out/downloads/jost-500.ttf\" \
	-DSTART_FONT_REGULAR=\"out/downloads/jost-400.ttf\" test/start/test.c $G/overlay.c $G/beam.c $G/data.S -o $O/test -l:libfreetype.a -lpng -lbrotlidec -lbz2 -lz -lm && (cd $O; ./test < /w/test/start/texts.txt)
