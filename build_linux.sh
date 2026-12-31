#!/bin/sh
# Builds build/pack (what a player unpacks into the mods folder) on Linux with MinGW, and tests it with Wine:
# apt install g++ g++-mingw-w64-x86-64 wine64 wine zlib1g-dev python3
# With a folder that has the game's skirt in a packs.rpf, and the shape.bin that says where: ./build_linux.sh FOLDER
set -eu
cd "$(dirname "$0")"
CXX=x86_64-w64-mingw32-g++
F="-std=c++17 -O2 -Wall -Wextra -Wno-cast-function-type -DNOMINMAX -DWIN32_LEAN_AND_MEAN -DPSAPI_VERSION=2 -D_WIN32_WINNT=0x0A00 -static -s"
rm -rf build; mkdir -p build/pack build/test
cp -r skirts "build/pack/Shorter Skirts"
x86_64-w64-mingw32-dlltool -d sdk/ViceHook.def -l build/libViceHook.a
x86_64-w64-mingw32-windres -I src src/plugin.rc -O coff -o build/plugin.res.o
$CXX $F -shared -Isdk -Isrc src/plugin.cpp build/plugin.res.o -Lbuild -lViceHook -o build/pack/ShorterSkirts.asi -Wl,--no-insert-timestamp & a=$!
$CXX $F -shared -Isdk -Isrc '-DUPDATE_HOST=L"127.0.0.1"' -DUPDATE_PORT=48217 -DUPDATE_FLAGS=0 '-DUPDATE_PATH=_wgetenv(L"T_TAG")' src/plugin.cpp -Lbuild -lViceHook -o build/asks-tests.asi & e=$!
$CXX $F -shared tests/fake_vicehook.cpp -o build/ViceHook.dll -Wl,--out-implib,build/libfake.a & b=$!
g++ -std=c++17 -O1 -g -Wall -Wextra -fsanitize=address,undefined -Isrc tests/shape.cpp -lz -o build/shape & c=$!
wait $a; wait $b; wait $c; wait $e
# Stand-in menus: as it is now, as it was before 2.0.0, with a name it may get one day; and a mod that only looks a bit like it.
menu() { echo "extern \"C\" __declspec(dllexport) int $2_CopyRuns() { return 1; } ${3-}" | $CXX $F -shared -x c++ - -o "build/$1.asi"; }
menu SolaceVI SVI; menu OutfitBodyManager OBM; menu "SolaceVI Extras" SVX
menu Later LTR 'extern "C" __declspec(dllexport) int LTR_HookChainSelfTest(char*, int) { return 0; }'
$CXX $F -shared -Isdk tests/fake_menu.cpp -o build/Addons.asi
$CXX $F tests/run.cpp build/libfake.a -o build/run.exe
build/shape
PWD0=$PWD
run() { env -i WINEPREFIX="$PWD0/build/wine$wine" HOME="$HOME" PATH="$PATH" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" "$@"; }
# A few Wines, so that none has too much to do. Each stays up until the end: one that is just closing takes a new program down with it.
wine=0; run wineserver -p >/dev/null 2>&1 || run wineserver -p >/dev/null 2>&1 || true  # one alone first: they share a folder in /tmp
for wine in 0 1 2 3 4 5 6 7; do (run wineserver -p; run wine wineboot -i) >/dev/null 2>&1 & done; wait || true
wine=0
done_() { for wine in 0 1 2 3 4 5 6 7; do run wineserver -k; done >/dev/null 2>&1 || true; }
trap done_ EXIT
ini='[skirt]\nshorter = %s\nhug = %s\n'
case_() {  # a mods folder of its own for each case
    d="build/test/$1"; mkdir -p "$d"; cp -r build/pack/* build/ViceHook.dll build/SolaceVI.asi build/run.exe "$d/"
    [ "$1" = nogame ] || printf '[updates]\ncheck = 0\n' > "$d/Shorter Skirts/options.ini"  # the tests don't ask GitHub
}
pids=""; r=0
next() { wine=$(((wine + 1) % 8)); }
go() {  # go NAME CASE [VARIABLE=VALUE...]: a run in the background
    next
    d="build/test/$1"; c=$2; shift 2
    (cd "$d"; run "$@" timeout 120 wine run.exe $c > out.txt) & pids="$pids $!"
}
for n in nomenu nogame other empty zero design unknown; do case_ $n; done
rm -r "build/test/empty/Shorter Skirts/Pleated Mini"
mkdir -p "build/test/other/SolaceVI Clothing/Pleated Mini"; echo > build/test/other/SolaceVIClothing.asi; echo '[piece]' > "build/test/other/SolaceVI Clothing/Pleated Mini/piece.ini"
printf "$ini" 0 0 > "build/test/zero/Shorter Skirts/Pleated Mini/settings.ini"
mkdir "build/test/design/Shorter Skirts/Purple"; echo '[design]' > "build/test/design/Shorter Skirts/Purple/design.ini"
mkdir build/test/unknown/game; head -c 4096 /dev/zero > build/test/unknown/game/packs.rpf
for n in nomenu nogame other empty zero design; do go $n $n; done
for x in "old menu/zero/OutfitBodyManager" "later menu/zero/Later" "not the menu/notmenu/SolaceVI Extras"; do
    n=${x%%/*}; m=${x##*/}; c=${x#*/}; c=${c%/*}; case_ "$n"; cp "build/$m.asi" "build/test/$n/"; printf "$ini" 0 0 > "build/test/$n/Shorter Skirts/Pleated Mini/settings.ini"
    go "$n" $c T_MENU="$m.asi"
done
go unknown unknown FAKE_GAME=game
if [ $# -gt 0 ]; then
    skirt() { case_ "$1"; cp "$game/shape.bin" "build/test/$1/Shorter Skirts/Pleated Mini/"; }
    options() { printf "$2" > "build/test/$1/Shorter Skirts/options.ini"; }
    game=$1; far="$PWD/build/far/Users/someone/My Games/GTA VI"; mkdir -p "$far/bin/x64" build/other; cp "$game/packs.rpf" "$far/"; head -c 700000 /dev/zero > build/other/packs.rpf
    for size in "3.5 100" "5 100" "0 100" "10 130" "5 0" "3,5 100"; do
        n="shape $size"; skirt "$n"
        printf "$ini" $size > "build/test/$n/Shorter Skirts/Pleated Mini/settings.ini"
        go "$n" shape FAKE_GAME="Z:$game"
    done
    # The page in the menu: a menu with add-ons.
    for n in "addon" "addon vise" "addon off" "addon app" "addon gone"; do
        c=$(echo $n | tr ' ' -); skirt "$n"; [ "$n" = "addon gone" ] || cp build/Addons.asi "build/test/$n/SolaceVI.asi"
        case $n in *off|*gone) options "$n" "[updates]\ncheck = 0\n[menu]\noff=1\n";; esac
        if [ "$n" = "addon vise" ]; then go "$n" $c FAKE_VISE=1 T_OPEN="Z:$far/packs.rpf" FAKE_ATTACH=2500; else go "$n" $c FAKE_GAME="Z:$game"; fi
    done
    skirt refused; go refused refused FAKE_GAME="Z:$game" FAKE_FAIL=-1 FAKE_NODS=1
    skirt "all refused"; go "all refused" answered FAKE_GAME="Z:$game" FAKE_FAIL=-1 FAKE_PLAY=1  # ViceHook without VISE: we answer for it here too
    skirt "storage off"; printf '[textures]\nstorage_hook=0\n' > "build/test/storage off/ViceHook.ini"; go "storage off" refused FAKE_GAME="Z:$game" FAKE_FAIL=9  # not where the player has switched that off
    skirt "at other env"; go "at other env" shape SOMEVI_GAME_DIR="Z:$far\\"
    # The game somewhere else, with ViceHook not knowing where: all of these hand over the same as "shape 3.5 100".
    skirt "at program"; cp "$game/packs.rpf" "build/test/at program/"; go "at program" shape
    skirt "at open"; go "at open" shape T_OPEN="Z:$far/packs.rpf"
    skirt "at env"; go "at env" shape LARP_GAME_DIR="Z:$far\\"
    skirt "at above"; go "at above" shape LARP_GAME_DIR="Z:$far/bin/x64"
    skirt "at options"; options "at options" "[game]\nfolder = \"Z:$far/\"\n[updates]\ncheck = 0\n"; go "at options" shape
    skirt "at options file"; options "at options file" "[game]\nfolder = Z:$far/packs.rpf\n[updates]\ncheck = 0\n"; go "at options file" shape
    skirt "at second"; go "at second" shape FAKE_GAME="Z:$PWD/build/other" LARP_GAME_DIR="Z:$far"  # the first one found is another version
    skirt "at wrong then open"; options "at wrong then open" "[game]\nfolder = C:/nowhere\n[updates]\ncheck = 0\n"; go "at wrong then open" shape T_OPEN="Z:$far/packs.rpf"
    # VISE, with a runner and a game in folders of their own, and the mods loaded before VISE has the game, as with VODKA.
    vise() { skirt "vise $1"; n=$1; c=$2; shift 2; go "vise $n" $c FAKE_VISE=1 T_OPEN="Z:$far/packs.rpf" "$@"; }
    vise open shape
    vise early shape FAKE_ATTACH=2500
    vise "not ready" late T_AFTER=0 FAKE_LATE=5000  # VISE has the game, and the game can't read files yet, as with Tequila
    skirt "not ready"; go "not ready" late FAKE_GAME="Z:$game" T_AFTER=0 FAKE_LATE=5000  # the same without VISE
    vise over shape FAKE_ATTACH=1000 FAKE_OVER=1
    vise late late T_AFTER=6000
    vise "one refused" shape FAKE_FAIL=9  # we answer for it ourselves
    vise refused refused FAKE_FAIL=9 FAKE_NODS=1
    settings="build/settings/app.skuza.vodka"; mkdir -p "$settings"; printf '{"theme": "x", "gameDir": "%s", "runnerDir": "C:\\\\VODKA"}' "$(echo "Z:$far" | sed 's|/|\\\\|g')" > "$settings/launcher-config.json"
    vise settings shape T_OPEN= T_APPDATA="Z:$PWD/build/settings"
    skirt unused; go unused unused FAKE_GAME="Z:$game" FAKE_UNREAD=1 FAKE_WORN=1
    skirt "at line"; next; (cd "build/test/at line"; run timeout 120 wine run.exe shape "--game=Z:$far" > out.txt) & pids="$pids $!"
    skirt "at start"; next; (cd "$far/bin"; run timeout 120 wine "$OLDPWD/build/test/at start/run.exe" shape > "$OLDPWD/build/test/at start/out.txt"; r=$?; mv handed.bin "$OLDPWD/build/test/at start/"; exit $r) & pids="$pids $!"
    skirt "late open"; go "late open" late T_OPEN="Z:$far/packs.rpf" T_AFTER=6000
    skirt "late unlocked"; cp "$game/packs.rpf" build/other/locked.rpf; mkdir build/locked build/shut; cp "$game/packs.rpf" build/locked/; cp "$game/packs.rpf" build/shut/
    go "late unlocked" late LARP_GAME_DIR="Z:$PWD/build/locked" T_LOCK="Z:$PWD/build/locked/packs.rpf" T_AFTER=0 T_FOR=8000
    skirt closed; go closed closed LARP_GAME_DIR="Z:$PWD/build/shut" T_LOCK="Z:$PWD/build/shut/packs.rpf"
    skirt wrongfolder; options wrongfolder "[game]\nfolder = D:/Games/GTA VI\n[updates]\ncheck = 0\n"; go wrongfolder wrongfolder
fi
# The update check, on a server of our own.
python3 tests/server.py 48217 "$PWD/build/asked.txt" & server=$!; trap 'kill $server; done_' EXIT; sleep 1
for t in v1.1.1 1.2 v2.0.0.1 v1.1.0 v1.0.2 v1.0 release v garbage missing slow off v1.1.1-beta v1.10.0; do
    n="news $t"; case_ "$n"; cp build/asks-tests.asi "build/test/$n/ShorterSkirts.asi"
    mkdir "build/test/$n/game"; head -c 4096 /dev/zero > "build/test/$n/game/packs.rpf"
    [ $t = off ] || rm "build/test/$n/Shorter Skirts/options.ini"
    want=; case $t in v1.1.1) want="Shorter Skirts 1.1.1 is out. Get it on GitHub or discord.gg";; 1.2) want="Shorter Skirts 1.2.0 is out";; v2.0.0.1) want="Shorter Skirts 2.0.0.1 is out";; v1.10.0) want="Shorter Skirts 1.10.0 is out";; esac
    go "$n" unknown FAKE_GAME=game T_TAG=/$t T_NEWS="$want"
done
for p in $pids; do wait $p || r=1; done
cat build/test/*/out.txt
for f in build/test/*/out.txt; do grep -q "^all passed" "$f" || { echo "FAIL  $f didn't get to its end, or failed"; r=1; }; done
if [ $# -gt 0 ]; then
    for f in "build/test/addon/handed.bin" "build/test/addon vise/handed.bin" "build/test/addon off/handed.bin" "build/test/addon gone/handed.bin" build/test/at*/handed.bin build/test/late*/handed.bin "build/test/not ready/handed.bin" "build/test/vise not ready/handed.bin" "build/test/vise open/handed.bin" "build/test/vise early/handed.bin" "build/test/vise over/handed.bin" "build/test/vise late/handed.bin" "build/test/vise settings/handed.bin"; do cmp "$f" "build/test/shape 3.5 100/handed.bin" && echo "ok    the same skirt: $f" || r=1; done
fi
if [ $# -gt 0 ]; then
    for f in "addon/size 5 100.bin" "addon vise/size 5 100.bin" addon/last.bin "addon vise/last.bin"; do cmp "build/test/$f" "build/test/shape 5 100/handed.bin" && echo "ok    the page's size is what settings.ini would give: $f" || r=1; done
    # and the next start of the game has the size that was saved
    rm build/test/addon/handed.bin; go addon shape FAKE_GAME="Z:$game"; wait $! || r=1
    cmp build/test/addon/handed.bin "build/test/shape 5 100/handed.bin" && echo "ok    the next start has the size picked on the page" || r=1
fi
if grep -q '"/off"' build/asked.txt || [ "$(wc -l < build/asked.txt)" != 13 ]; then echo "FAIL  the update check asked when it shouldn't, or not once each"; r=1; else echo "ok    the update check asks once, and not when it's off"; fi
exit $r
