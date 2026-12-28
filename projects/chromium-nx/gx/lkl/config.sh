# config.sh LINUX CROSS FILE...: configures the kernel: LKL's defconfig, then the lines of the FILEs.
# Both kernel builds run it, and build with KCONFIG=gx_defconfig.
set -eu
L=$1 CROSS=$2; shift 2
C=$L/arch/lkl/configs
# Two things without an option: tracing, and a table of 4096 interrupts (a megabyte).
if grep -q '^	select TRACING$' "$L/arch/lkl/Kconfig"; then
	sed -i '/^	select TRACING$/d' "$L/arch/lkl/Kconfig"
	sed -i 's/^#define NR_IRQS	.*/#define NR_IRQS			((int)IRQ_STATUS_BITS)/' "$L/arch/lkl/include/asm/irq.h"
fi
cat "$C/defconfig" "$@" >"$C/gx_defconfig.new"
if [ -e "$L/.config" ] && cmp -s "$C/gx_defconfig.new" "$C/gx_defconfig"; then
	rm "$C/gx_defconfig.new"
	exit
fi
mv "$C/gx_defconfig.new" "$C/gx_defconfig"
rm -f "$L/tools/lkl/lib/lkl.o"
make -C "$L" ARCH=lkl CROSS_COMPILE="$CROSS" gx_defconfig >/dev/null
# An option that depends on one that is off is dropped without a word.
grep -hE '^(# )?CONFIG_' "$@" | while read -r line; do
	case $line in
	"# "*) line=${line#\# }; ! grep -q "^${line%% *}=" "$L/.config" ;;
	*) grep -qxF "$line" "$L/.config" ;;
	esac || { echo "the kernel did not take: $line"; rm "$L/.config"; exit 1; }
done
