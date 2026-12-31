#!/usr/bin/env bash
# Chạy mọi bộ dò trên Vigil Engine, cùng danh sách mục với đáp án Windows.
#   bash tests/compat/run.sh <vigil-run> <thư mục probes> <thư mục đáp án> <thư mục ra> [giây mỗi mục]
# Đặt VIGIL_MONO=<thư mục Wine Mono đã giải nén> để chạy cả bộ dò .NET (tools/wine-mono/dung.sh).
# Đặt RUNNER để chạy qua qemu: RUNNER="qemu-aarch64 -L /usr/aarch64-linux-gnu"
R=$(realpath "$1"); P=$(realpath "$2"); W=$(realpath "$3"); mkdir -p "$4"; O=$(realpath "$4"); T=${5:-90}
JOBS=${JOBS:-$(nproc)}
tmp=$(mktemp -d)
one() { # arch probe
    arch=$1 name=$2
    d="$tmp/$arch/$name"; mkdir -p "$d" "$O/$arch"
    cp "$P/$arch"/*.dll "$d/" 2>/dev/null
    cp "$P/$arch/$name.exe" "$d/" || return
    while IFS= read -r s || [ -n "$s" ]; do
        s=$(printf %s "$s" | tr -d '\r\357\273\277'); [ -z "$s" ] && continue
        out="$O/$arch/$name.$s.txt"
        (cd "$d" && VIGIL_ROOT="$d/c" timeout -s KILL "$T" $RUNNER "$R" "$d/$name.exe" "$s" </dev/null >"$out" 2>"$O/$arch/$name.$s.err")
        rc=$?
        [ $rc = 137 ] && code=timeout || code=$(printf '%08x' $rc)
        printf '\n#exit %s\n' "$code" >>"$out"
        tail -c 4000 "$O/$arch/$name.$s.err" >"$O/$arch/$name.$s.tail"; rm -f "$O/$arch/$name.$s.err"
    done <"$W/a/$arch/$name.list"
    rm -rf "$d"
}
for arch in x64 x86; do
    for l in "$W/a/$arch"/*.list; do
        [ -e "$l" ] || continue
        name=$(basename "$l" .list)
        one "$arch" "$name" &
        while [ "$(jobs -rp | wc -l)" -ge "$JOBS" ]; do sleep 0.2; done
    done
done
wait
rm -rf "$tmp"
