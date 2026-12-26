# list again what the app names and the hand-written layer lacks (stand-ins must not hide real functions)
cd "$(dirname "$0")/../.."; rm -rf atlb/b/api-impl.jar atlb/b/src/api-impl/hax.jar*   # they still have the stand-in classes of last time
bash build/java/build.sh > b0.log 2>&1 || { tail -20 b0.log; exit 1; }
touch miss.txt; cp miss.txt miss.old; python3 -I build/java/missing.py apk/tv.apk a64/atl/usr/lib/java/dex/art/*-hostdex.jar atlb/b/ghax.jar atlb/b/api-impl.jar > miss.txt; python3 -I build/java/supers.py sdk/android-34/android.jar apk/tv.apk atlb/b/api-impl.jar atlb/b/ghax.jar a64/atl/usr/lib/java/dex/art/*-hostdex.jar >> miss.txt 2> byhand.txt; wc -l miss.old miss.txt
