#!/bin/sh
find "$PWD/Shotcut.app" -type f -print0 |
  while IFS= read -r -d '' bin; do
    file -b "$bin" | head -1 | grep -q Mach-O || continue
    minos=$(vtool -show-build "$bin" | awk '/minos/ {print $2; exit}')
    [ "$minos" = "12.0" ] || printf '%s\t%s\n' "$minos" "$bin"
    archs=$(lipo -archs "$bin" 2>/dev/null)
    has_x86=0
    has_arm=0
    for arch in $archs; do
      case $arch in
        x86_64) has_x86=1 ;;
        arm64) has_arm=1 ;;
      esac
    done
    if [ "$has_x86" -ne 1 ] || [ "$has_arm" -ne 1 ]; then
      printf '%s\t%s\n' "${archs:-not-mach-o}" "$bin"
    fi
  done

