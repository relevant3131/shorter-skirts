#!/bin/sh
# Builds build/pack (what a player unpacks into the mods folder) on Linux with MinGW, and tests it with Wine:
# apt install g++ g++-mingw-w64-x86-64 wine64 wine zlib1g-dev python3
# With a folder that has the game's skirt in a packs.rpf, and the shape.bin that says where: ./build_linux.sh FOLDER
set -eu
cd "$(dirname "$0")"
CXX=x86_64-w64-mingw32-g++
F="-std=c++17 -O2 -Wall -Wextra -Wno-cast-function-type -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DPSAPI_VERSION=2 -static -s"
rm -rf build; mkdir -p build/pack build/test
cp -r skirts "build/pack/Shorter Skirts"
x86_64-w64-mingw32-dlltool -d sdk/ViceHook.def -l build/libViceHook.a
x86_64-w64-mingw32-windres -I src src/plugin.rc -O coff -o build/plugin.res.o
$CXX $F -shared -Isdk -Isrc src/plugin.cpp build/plugin.res.o -Lbuild -lViceHook -o build/pack/ShorterSkirts.asi -Wl,--no-insert-timestamp & a=$!
$CXX $F -shared tests/fake_vicehook.cpp -o build/ViceHook.dll -Wl,--out-implib,build/libfake.a & b=$!
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc tests/shape.cpp -lz -o build/shape & c=$!
wait $a; wait $b; wait $c
echo 'extern "C" __declspec(dllexport) int OBM_CopyRuns() { return 1; }' | $CXX $F -shared -x c++ - -o build/OutfitBodyManager.asi
$CXX $F tests/run.cpp build/libfake.a -o build/run.exe
build/shape
run() { env -i HOME="$HOME" PATH="$PATH" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" "$@"; }
run wine wineboot -i >/dev/null 2>&1 || true
ini='[skirt]\nshorter = %s\nhug = %s\n'
case_() {  # a mods folder of its own for each case
    d="build/test/$1"; mkdir -p "$d"; cp -r build/pack/* build/ViceHook.dll build/OutfitBodyManager.asi build/run.exe "$d/"
}
for n in nomenu nogame other empty zero design unknown; do case_ $n; done
rm -r "build/test/empty/Shorter Skirts"
mkdir -p "build/test/other/SolaceVI Clothing/Pleated Mini"; echo > build/test/other/SolaceVIClothing.asi; echo '[piece]' > "build/test/other/SolaceVI Clothing/Pleated Mini/piece.ini"
printf "$ini" 0 0 > "build/test/zero/Shorter Skirts/Pleated Mini/settings.ini"
mkdir "build/test/design/Shorter Skirts/Purple"; echo '[design]' > "build/test/design/Shorter Skirts/Purple/design.ini"
mkdir build/test/unknown/game; head -c 4096 /dev/zero > build/test/unknown/game/packs.rpf
pids=""
for n in nomenu nogame other empty zero design; do (cd build/test/$n; run wine run.exe $n > out.txt) & pids="$pids $!"; done
(cd build/test/unknown; run FAKE_GAME=game wine run.exe unknown > out.txt) & pids="$pids $!"
if [ $# -gt 0 ]; then
    for size in "3.5 100" "0 100" "10 130" "5 0" "3,5 100"; do
        n="shape $size"; case_ "$n"; cp "$1/shape.bin" "build/test/$n/Shorter Skirts/Pleated Mini/"
        printf "$ini" $size > "build/test/$n/Shorter Skirts/Pleated Mini/settings.ini"
        (cd "build/test/$n"; run FAKE_GAME="Z:$1" wine run.exe shape > out.txt) & pids="$pids $!"
    done
    case_ refused; cp "$1/shape.bin" "build/test/refused/Shorter Skirts/Pleated Mini/"
    (cd build/test/refused; run FAKE_GAME="Z:$1" FAKE_FAIL=9 wine run.exe refused > out.txt) & pids="$pids $!"
fi
r=0; for p in $pids; do wait $p || r=1; done
cat build/test/*/out.txt
exit $r
