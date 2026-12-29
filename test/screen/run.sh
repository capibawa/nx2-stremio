# run.sh: what the console shows, on this PC, with Vulkan's own checks of how it is used. test.c: the pictures (gx/draw.c, gx/shaders), out/test/screen/NAME.rgba,
# against answers.npz; console.c: the window (gx/nx/screen.c), with a console that is made up; program.c: programs that draw with it, too (gx/vulkan.c)
O=out/test/screen G=projects/chromium-nx/gx C="-g -Wall -Iout/shaders -Iprojects/chromium-nx/gx -Itest/screen -DGX_1080P"; mkdir -p $O; rm -f $O/*.rgba
[ -e /usr/include/vulkan ] || apt-get install -y --no-install-recommends mesa-vulkan-drivers libvulkan-dev vulkan-validationlayers > /dev/null 2>&1 ||
	{ apt-get update && apt-get install -y --no-install-recommends mesa-vulkan-drivers libvulkan-dev vulkan-validationlayers; } > $O/log 2>&1 || { tail $O/log; exit 1; }   # until the container has them
gcc -O2 $C test/screen/test.c $G/draw.c -o $O/test -lvulkan -lm && gcc -O1 $C -D_GNU_SOURCE -Itest/screen/console -fsanitize=address,undefined test/screen/console.c $G/draw.c -o $O/console -lvulkan -lm &&
	gcc -O1 $C -fsanitize=address,undefined test/screen/program.c $G/draw.c $G/vulkan.c -o $O/program -lvulkan || exit 1
one() { timeout 400 "${@:2}" > $O/$1.log 2>&1; local r=$?; cut -c1-300 $O/$1.log; [ $r = 0 ] && ! grep -q 'Validation\|runtime error' $O/$1.log; }
one test env CHECK=1 $O/test $O & t=$!; one program env ASAN_OPTIONS=detect_leaks=0 $O/program & p=$!
one console env ASAN_OPTIONS=detect_leaks=0 $O/console; r=$?; wait $p || r=1; wait $t && python3 test/screen/compare.py $O || r=1; rm -f $O/*.rgba; exit $r
