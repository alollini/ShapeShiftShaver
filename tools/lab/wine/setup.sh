#!/bin/sh
# setup.sh: Windows lab (0.1.49) - MinGW, Wine, SDL2 for MinGW, a Wine prefix.
# WIN=/tmp/win by default. The session's own Linux: no sudo there.
WIN=${WIN:-/tmp/win}; set -e
mkdir -p $WIN/dl $WIN/sdl2 $WIN/bin $WIN/inc $WIN/run/UNIX
DEBIAN_FRONTEND=noninteractive apt-get install -y -q mingw-w64 g++-mingw-w64-x86-64-posix \
  gcc-mingw-w64-x86-64-posix wine64 xvfb xdotool imagemagick > $WIN/apt.log 2>&1
V=2.32.10	# SDL2 for MinGW (libsdl.org is reachable; GitHub's API may not be)
[ -f $WIN/dl/SDL2-devel-$V-mingw.tar.gz ] ||
  curl -s -m 300 -o $WIN/dl/SDL2-devel-$V-mingw.tar.gz https://www.libsdl.org/release/SDL2-devel-$V-mingw.tar.gz
tar -xzf $WIN/dl/SDL2-devel-$V-mingw.tar.gz -C $WIN/sdl2	# its own folder; nothing in it is run
P=$WIN/sdl2/SDL2-$V/x86_64-w64-mingw32
cat > $WIN/bin/sdl2-config <<EOS
#!/bin/sh
# stand-in for SDL2's sdl2-config (MinGW cross build)
case "\$1" in
  --cflags) echo "-I$P/include -I$P/include/SDL2 -Dmain=SDL_main" ;;
  --libs|--static-libs) echo "-L$P/lib -lmingw32 -lSDL2main -lSDL2 -mwindows -lm -ldinput8 -ldxguid -ldxerr8 -luser32 -lgdi32 -lwinmm -limm32 -lole32 -loleaut32 -lshell32 -lsetupapi -lversion -luuid" ;;
  --version) echo $V ;;
esac
EOS
chmod +x $WIN/bin/sdl2-config
for h in WS2tcpip.h:ws2tcpip.h WinSock2.h:winsock2.h Windows.h:windows.h; do
  ln -sf /usr/x86_64-w64-mingw32/include/${h#*:} $WIN/inc/${h%%:*}; done
cp /usr/lib/gcc/x86_64-w64-mingw32/*-posix/libgcc_s_seh-1.dll /usr/x86_64-w64-mingw32/lib/libwinpthread-1.dll $WIN/run/
mkdir -p /run/user/$(id -u) && chmod 700 /run/user/$(id -u)	# Wine 9.0's server needs it
WINEPREFIX=$WIN/prefix WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=" XDG_RUNTIME_DIR=/run/user/$(id -u) \
  DISPLAY=${DISPLAY:-:78} /usr/lib/wine/wine64 wineboot -i > $WIN/wineboot.log 2>&1 || true
echo "Windows lab ready in $WIN"
