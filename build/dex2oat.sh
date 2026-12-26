# build the changed compiler (dex2oat: one program with ART's compiler and VIXL, for ARM64 code only) and the hook that opens the compiled core library, for arm64 with clang
# dex2oat.sh [dex2oat|hook]: from art/rel (art_standalone, the version of the package) into art/out
cd "$(dirname "$0")/.."; TOP=$PWD
[ -e /.dockerenv ] || exec docker run --rm $STOP -v $TOP:/tmp/w atl-build bash /tmp/w/build/dex2oat.sh "$@"   # Alpine's clang: an older one does not take the headers of its GCC. The program has the names of its headers in it: always the same ones
R=$TOP/art/rel; O=$TOP/art/out; V=$TOP/art/vixl-8.0.0/src; S=$TOP/a64/atldev; mkdir -p $O/gen; cd $R
CXX="clang++ --target=aarch64-alpine-linux-musl --sysroot=$S --gcc-toolchain=$S/usr -stdlib=libstdc++"
F="-std=gnu++17 -fno-rtti -O2 -fPIC -fstrict-aliasing -fvisibility=protected -w -Wno-invalid-offsetof -DANDROID -DNDEBUG -D__STDC_FORMAT_MACROS -D__STDC_CONSTANT_MACROS -DBUILDING_LIBART=1
 -DART_DEFAULT_GC_TYPE_IS_CMS -DIMT_SIZE=64 -DART_FRAME_SIZE_LIMIT=1736 -DART_DEFAULT_COMPACT_DEX_LEVEL=none -DART_BASE_ADDRESS=0x60000000 -DART_BASE_ADDRESS_MIN_DELTA=-0x1000000 -DART_BASE_ADDRESS_MAX_DELTA=0x1000000
 -DART_DEFAULT_INSTRUCTION_SET_FEATURES=default -DART_ENABLE_CODEGEN_arm64 -DVIXL_INCLUDE_TARGET_A64 -DVIXL_CODE_BUFFER_MALLOC"
for a in arm arm64 x86 x86_64; do F="$F -DART_STACK_OVERFLOW_GAP_$a=8192"; done; for a in mips mips64; do F="$F -DART_STACK_OVERFLOW_GAP_$a=16384"; done
for i in art art/libelffile art/libartbase art/libdexfile art/libartpalette/include art/libprofile art/cmdline art/disassembler art/runtime art/compiler art/dex2oat art/dex2oat/include art/dexlayout art/tools/cpp-define-generator art/sigchainlib libbase/include libnativehelper/include libnativehelper/include/nativehelper libnativehelper/include_jni libnativehelper/platform_include libnativehelper/header_only_include libziparchive/include system/core/include system/core/liblog/include system/core/libcutils/include external; do [ -d $i ] && F="$F -I$R/$i"; done
F="$F -I$O/gen -isystem $V"
for w in "$@"; do case $w in
 dex2oat) operators() { for h in "${@:2}"; do python3 art/tools/generate_operator_out.py $1 $1/$h > $O/gen/$(basename $h).cc; done; }
  $CXX $F -S art/tools/cpp-define-generator/asm_defines.cc -o $O/gen/asm_defines.S && python3 art/tools/cpp-define-generator/make_header.py $O/gen/asm_defines.S > $O/gen/asm_defines.h || exit 1
  operators art/dex2oat dex/dex_to_dex_compiler.h driver/compiler_driver.h linker/image_writer.h
  operators art/compiler driver/compiler_options.h linker/linker_patch.h optimizing/{locations,optimizing_compiler_stats}.h
  sources() { sed -n "/^libart-compiler-defaults_$1 *=/,/[^\\\\]\$/p" art/compiler/Android.mk | grep -o '[a-z0-9_/]*\.cc' | sed 's#^#art/compiler/#'; }
  { ls art/dex2oat/{dex2oat,dex2oat_options,dex/dex_to_dex_compiler,dex/quick_compiler_callbacks,driver/compiler_driver}.cc
    ls art/dex2oat/linker/{elf_writer,elf_writer_quick,image_writer,multi_oat_relative_patcher,oat_writer,relative_patcher,arm/relative_patcher_arm_base,arm64/relative_patcher_arm64}.cc
    sources SRCS; sources arm64_CODEGEN_SRCS; ls art/compiler/optimizing/{instruction_simplifier,nodes}_shared.cc art/libelffile/*/*.cc $O/gen/*.h.cc
    ls $V/*.cc $V/aarch64/*.cc | grep -vE 'simulator|debugger'; } > $O/list
  compile() { $CXX $F -ffunction-sections -fdata-sections -include string.h -Dftruncate64=ftruncate -c -o $O/o/${1//\//_}.o $1 || { echo "FAILED $1"; return 255; }; }   # musl's headers lack these two
  rm -rf $O/o; mkdir $O/o; export CXX F O; export -f compile; xargs -P$(nproc) -I{} bash -c 'compile {}' < $O/list || exit 1
  $CXX -fuse-ld=lld -Wl,--gc-sections,--icf=safe -o $O/dex2oat $O/o/*.o -L$S/usr/lib/art -L$S/usr/lib -lprofile -lart-dexlayout -lart -ldexfile -lartbase -lartpalette -lbase -lcrypto -llzma -l:liblz4.so.1 -lz -latomic -Wl,-rpath-link,$S/usr/lib/art:$S/usr/lib -Wl,-rpath,/usr/lib/art && ls -la $O/dex2oat || exit 1;;
 hook) $CXX $F -shared -fvisibility=default -fuse-ld=lld -o $O/libartcore.so $TOP/src/artcore.cc -L$S/usr/lib/art -L$S/usr/lib -lart -ldexfile -lartbase -Wl,-rpath-link,$S/usr/lib/art:$S/usr/lib -Wl,-rpath,/usr/lib/art && ls -la $O/libartcore.so || exit 1;;
esac; done
