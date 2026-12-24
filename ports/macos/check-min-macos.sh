#!/bin/bash
# usage: ports/macos/check-min-macos.sh <bundle>...
#        ports/macos/check-min-macos.sh --min <version> <file>...
# Fails when a Mach-O file needs a newer macOS than its bundle promises: the "minos" of every slice
# must not exceed the LSMinimumSystemVersion of any bundle around the file. The app would otherwise
# pass on the build machine and be refused by the systems its Info.plist claims to support.
set -euo pipefail
usage() { sed -n '2,3s/^# //p' "$0" >&2; exit 2; }
fixed=""
if [ "${1:-}" = --min ]; then [ $# -ge 3 ] || usage; fixed="$2"; shift 2; fi
[ $# -ge 1 ] || usage
ver_ok='^[0-9]+(\.[0-9]+){0,2}$'
newer() { # a b: true when version a is newer than b
    awk -v a="$1" -v b="$2" 'BEGIN{split(a,x,".");split(b,y,".");for(i=1;i<=3;i++){if(x[i]+0>y[i]+0)exit 0;if(x[i]+0<y[i]+0)exit 1}exit 1}'
}
bad=0; count=0
fail() { echo "check-min-macos: $*" >&2; bad=1; }
minos_of() { # one version per architecture slice (LC_BUILD_VERSION, or LC_VERSION_MIN_MACOSX in old files)
    otool -l -arch all "$1" | awk '$1=="cmd"{c=$2} c=="LC_BUILD_VERSION"&&$1=="minos"{print $2} c=="LC_VERSION_MIN_MACOSX"&&$1=="version"{print $2}'
}
check_file() { # file limit what
    local v vs
    vs="$(minos_of "$1")"
    [ -n "$vs" ] || { fail "$1 has no minimum macOS version"; return; }
    for v in $vs; do
        if newer "$v" "$2"; then fail "$1 needs macOS $v, but $3 says $2"; fi
    done
}
is_macho() { file -b "$1" | grep -q 'Mach-O'; }

if [ -n "$fixed" ]; then
    [[ "$fixed" =~ $ver_ok ]] || usage
    for f in "$@"; do
        is_macho "$f" || { fail "$f is not a Mach-O file"; continue; }
        count=$((count+1)); check_file "$f" "$fixed" "the limit"
    done
else
    for top in "$@"; do
        [ -f "$top/Contents/Info.plist" ] || { fail "$top is not a bundle"; continue; }
        n=0
        while IFS= read -r plist; do
            b="${plist%/Contents/Info.plist}"
            lim="$(/usr/libexec/PlistBuddy -c 'Print :LSMinimumSystemVersion' "$plist" 2>/dev/null || true)"
            [[ "$lim" =~ $ver_ok ]] || { fail "$b has no usable LSMinimumSystemVersion"; continue; }
            while IFS= read -r f; do
                is_macho "$f" || continue
                n=$((n+1)); check_file "$f" "$lim" "the Info.plist of $(basename "$b")"
            done < <(find "$b" -type f)
        done < <(find "$top" -path '*/Contents/Info.plist' -type f)
        [ "$n" -gt 0 ] || fail "$top holds no Mach-O file"
        count=$((count+n))
    done
fi
[ "$bad" = 0 ] || exit 1
echo "check-min-macos: $count checks passed"
