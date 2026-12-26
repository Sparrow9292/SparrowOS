#!/bin/bash
set -eu
check(){
    local name=$1
    shift
    gcc -O1 -Wall -Wextra -fsanitize=undefined -fno-sanitize-recover=all "tests/test_$name.c" "$@" -o "build/test_$name"
    case "$name" in
      app) build/test_app build/hello.spx ;;
      paths|fat) "build/test_$name" build/SparrowMedia-0.23.img ;;
      *) "build/test_$name" ;;
    esac
}
ram=(src/ramformat.c src/disk.c src/fat.c)
check ramformat "${ram[@]}"
check tree "${ram[@]}"
check editor src/editor.c "${ram[@]}"
check archive -DSPARROW_SETTINGS_LAB src/archive.c "${ram[@]}"
check compiler src/compiler.c src/app.c
check app src/app.c
check block src/disk.c
check fat src/fat.c
check paths src/fat.c
check memory src/memory.c
check service src/service.c
check settings -DSPARROW_SETTINGS_LAB src/settings.c
check usb src/usb_protocol.c
