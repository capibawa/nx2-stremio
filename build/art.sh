# art.sh: Android's runtime for the console, from projects/art_standalone, into out/art/: libart.so (with what Android has in some fifteen libraries beside it),
# dex2oat (with ART's compiler and VIXL in it), libjavacore.so and libopenjdk.so (what Java's core library has in C), libandroidfw.so (an app's resources, for the layer)
set -eE -o pipefail; TOP=$PWD R=$PWD/projects/art_standalone O=$PWD/out/art V=$PWD/out/downloads/vixl-8.0.0/src S=/arm64/dev; rm -rf $O/new; mkdir -p $O/{gen,new}
# what another compiler made is made again
clang --version | cmp -s - $O/compiler || { rm -rf $O/o; clang --version > $O/compiler; }; cd $R
T="--target=aarch64-alpine-linux-musl --sysroot=$S --gcc-toolchain=$S/usr"
C="-O2 -fPIC -fstrict-aliasing -fno-omit-frame-pointer -ffunction-sections -fdata-sections -w -DANDROID -DNDEBUG -D_FILE_OFFSET_BITS=64 -D_LARGEFILE64_SOURCE -D_GNU_SOURCE -Ilibbase/include -Isystem/core/include -Ilibnativehelper/include -Ilibnativehelper/include/nativehelper"
ART="-std=gnu++17 -fno-rtti -fvisibility=protected -Wno-invalid-offsetof -D__STDC_FORMAT_MACROS -D__STDC_CONSTANT_MACROS -DBUILDING_LIBART=1 -DVIXL_INCLUDE_TARGET_A64 -DVIXL_CODE_BUFFER_MALLOC
 -DART_DEFAULT_GC_TYPE_IS_CMS -DIMT_SIZE=64 -DART_FRAME_SIZE_LIMIT=1736 -DART_DEFAULT_COMPACT_DEX_LEVEL=none -DART_BASE_ADDRESS=0x60000000 -DART_BASE_ADDRESS_MIN_DELTA=-0x1000000 -DART_BASE_ADDRESS_MAX_DELTA=0x1000000
 -DART_DEFAULT_INSTRUCTION_SET_FEATURES=default -DART_ENABLE_CODEGEN_arm64 $(printf ' -DART_STACK_OVERFLOW_GAP_%s=8192' arm arm64 x86 x86_64) $(printf ' -DART_STACK_OVERFLOW_GAP_%s=16384' mips mips64)
 $(printf ' -I%s' $O/gen art art/lib{elffile,artbase,dexfile,artpalette/include,profile} art/{sigchainlib,cmdline,disassembler,runtime,compiler,dex2oat,tools/cpp-define-generator} libziparchive/include) -isystem $V"
ART=$(echo $ART); CXX="clang++ $T -stdlib=libstdc++"
# what ART's own tools write; what is the same as last time keeps its date
$CXX $C $ART -S art/tools/cpp-define-generator/asm_defines.cc -o $O/new/asm_defines.S; python3 art/tools/cpp-define-generator/make_header.py $O/new/asm_defines.S > $O/new/asm_defines.h
python3 art/runtime/interpreter/mterp/gen_mterp.py $O/new/mterp_arm64.S art/runtime/interpreter/mterp/arm64/*.S
operators() { mkdir -p $O/new/$1; for h in "${@:2}"; do python3 art/tools/generate_operator_out.py $R/art/$1 $R/art/$1/$h > $O/new/$1/${h//\//_}.cc; done; }
operators libartbase arch/instruction_set.h base/{allocator,unix_file/fd_file}.h
operators libdexfile dex/{dex_file,dex_file_layout,dex_instruction,dex_instruction_utils,invoke_type,method_reference}.h
operators runtime base/{callee_save_type,locks}.h {class_loader_context,class_status,debugger,gc_root,image,instrumentation,indirect_reference_table,jdwp_provider,lock_word,oat,object_callbacks,process_state,stack,suspend_reason,thread,thread_state,trace}.h \
	gc/{allocator_type,allocator/rosalloc,collector_type,collector/gc_type,heap,space/region_space,space/space,weak_root_state}.h jdwp/{jdwp,jdwp_constants}.h ti/agent.h verifier/verifier_enums.h
operators dex2oat dex/dex_to_dex_compiler.h driver/compiler_driver.h linker/image_writer.h
operators compiler driver/compiler_options.h linker/linker_patch.h optimizing/{locations,optimizing_compiler_stats}.h
rsync -rc --delete $O/new/ $O/gen/
# PART 'OPTIONS' SOURCES: what PART is made of, and how. ninja compiles only what has changed since the last time
declare -A objects; exec 3> $O/build.ninja
printf '%s\n' "builddir = $O" 'rule compile' "  command = \$cc $T $C \$options -MD -MF \$out.d -c -o \$out \$in" '  depfile = $out.d' '  deps = gcc' '  description = $in' >&3
all() { local part=$1 options=$2 s o cc; shift 2
	for s in "$@"; do
		o=$O/o/$part/$(tr / _ <<< ${s#$TOP/}).o; objects[$part]+=" $o"; case $s in *.c|*.S) cc=clang;; *) cc='clang++ -stdlib=libstdc++';; esac
		printf '%s\n' "build $o: compile $s" "  cc = $cc" "  options = $([ "$cc" = clang ] && echo "${options/-std=gnu++??/}" || echo "$options")" >&3
	done; }
sources() { find "$@" \( -name '*.cc' -o -name '*.cpp' -o -name '*.c' \) | sort; }
ZIP="-std=gnu++20 -DZLIB_CONST -DINCFS_SUPPORT_DISABLED=1 -Ilibziparchive/include -Ilibziparchive/incfs_support/include"
all art "$ART -Isystem/core/libnativebridge/include -I.." art/runtime/arch/arm64/{jni_entrypoints,memcmp16,quick_entrypoints}_arm64.S $O/gen/mterp_arm64.S \
	$(sources art/{runtime,libartbase,libdexfile,libprofile,libartpalette,sigchainlib,openjdkjvm,libelffile/stream} $O/gen/{runtime,libartbase,libdexfile} system/core/libnativebridge)
all art "$ZIP" $(sources libbase libziparchive); all art "-std=gnu23" $(sources system/core/liblog); all art "-std=gnu++17" $(sources libnativehelper)
all dex2oat "$ART -include string.h -Dftruncate64=ftruncate" $(sources art/{compiler,dex2oat,libelffile/elf} $O/gen/{compiler,dex2oat}) $(ls $V/*.cc $V/aarch64/*.cc | grep -vE 'simulator|debugger')   # musl's headers lack these two
all androidfw "$ZIP -Ilibandroidfw/include -Iincfs/util/include -Isystem/core/libutils/include" $(sources libandroidfw incfs system/core/libutils)
all javacore "-std=gnu++17 -Ilibcore/include -DU_USING_ICU_NAMESPACE=0" $(sources libcore/luni/src/main/native)
all openjdk "-Ilibcore/include -DLINUX -D__GLIBC__ -Ilibcore/ojluni/src/main/native -Iexternal/fdlibm" $(sources libcore/ojluni/src/main/native)
all openjdk "-D_IEEE_LIBM -fno-strict-aliasing -D__LITTLE_ENDIAN" $(sources external/fdlibm)
exec 3>&-; ninja -f $O/build.ninja -k 0
# libart.so shows only what the others here call, what starts Java, and Android's log for the app's libraries (liblog.so in image/usr/lib)
names() { llvm-nm --format=just-symbols "$@" | grep . | sort -u; }
comm -12 <(names -u ${objects[dex2oat]} ${objects[androidfw]} ${objects[javacore]} ${objects[openjdk]}) <(names --defined-only -g ${objects[art]}) > $O/shown
{ echo '{ global: JNI_CreateJavaVM; __android_log_*;'; sed 's/$/;/' $O/shown; echo 'local: *; };'; } > $O/libart.map
link() { local out=$1; shift; $CXX -fuse-ld=lld -Wl,--gc-sections,--icf=safe,-z,defs -o $O/$out "$@" -L$O -L$S/usr/lib; ls -la $O/$out; }
link libart.so -shared -Wl,-soname,libart.so,--version-script=$O/libart.map ${objects[art]} $TOP/out/bionic/libbionic.so -l:liblz4.so.1 -lz
link libandroidfw.so -shared -Wl,-soname,libandroidfw.so ${objects[androidfw]} -lart -lz &
link libjavacore.so -shared -Wl,-soname,libjavacore.so ${objects[javacore]} -lart -lexpat -licuuc -licui18n -lz &
link libopenjdk.so -shared -Wl,-soname,libopenjdk.so ${objects[openjdk]} -lart -licuuc -lz &
link dex2oat ${objects[dex2oat]} -lart -lcrypto -llzma -l:liblz4.so.1 -lz -Wl,-rpath,/usr/lib/art,-rpath-link,$S/usr/lib &
wait -n; wait -n; wait -n; wait -n
