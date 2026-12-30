# This DLL can be compiled on Linux using `clang` as a cross-compiler.
# This roughly follows the approach outlined at https://jake-shadle.github.io/xwin/#how.
#
# Install `clang` and `lld` on your distro. We use the MSVC-compatible flavors `clang-cl` and `lld-link` for compilation.
#
# Download and extract the `xwin` downloader: https://github.com/Jake-Shadle/xwin/releases
#
# Use `xwin` to download MSVC header and lib files for 32-bit:
#
#   ./xwin-0.5.0-x86_64-unknown-linux-musl/xwin --accept-license --arch x86 splat --output ./vendor/xwin
#
# To compile the DLL using the below commands, run:
#
#   git submodule update --init
#   make

SHELL := /bin/bash

CLANG=clang-cl

compile:
	$(CLANG) -target i386-pc-windows-msvc -ferror-limit=10 -fuse-ld=lld-link \
		-Wno-inconsistent-missing-override \
		/std:c++20 /EHsc /LD /MD \
		/W3 \
		/Gy /Gd /O2 /Oi \
		/D "_WIN32" /D "NDEBUG" /D "_UNICODE" /D "UNICODE" \
		/D "_USRDLL" /D "_WINDLL" \
		/imsvc vendor/xwin/crt/include /imsvc vendor/xwin/sdk/include/ucrt /imsvc vendor/xwin/sdk/include/um /imsvc vendor/xwin/sdk/include/shared \
		/I vendor/gzcom-dll/gzcom-dll/include \
		/I vendor/wil/include \
		/I vendor/sc4-dll-utilities/sc4-dll-utilities/include \
		/o memo.better-trains.dll \
		src/*.cpp \
		vendor/gzcom-dll/gzcom-dll/src/{cRZCOMDllDirector,cRZBaseString,cRZBaseSystemService,cRZBaseUnknown,PersistResourceKeyFilterBase,PersistResourceKeyFilterByTypeAndGroup}.cpp \
		vendor/sc4-dll-utilities/sc4-dll-utilities/src/{FileSystem,LogDirectoryManager,Logger,Patcher,SC4VersionDetection,StringConversion,Utf8TextOFStream}.cpp \
		/link /libpath:vendor/xwin/crt/lib/x86 /libpath:vendor/xwin/sdk/lib/um/x86 /libpath:vendor/xwin/sdk/lib/ucrt/x86 \
		version.lib ole32.lib
#
# /GL = whole program optimization -> not supported by clang
# /W3 = Wall
# /Gy = put each function in own section
# /Gd = __cdecl default calling convention
# /MD = use DLL runtime (related with /LD)
# /FC = full path diagnosticts -> not supported, not needed

dat:
	dbpf-import -o memo.better-trains.dat scripts/automata_rear_train_carriage.lua

.PHONY: compile dat
