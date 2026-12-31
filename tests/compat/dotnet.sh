#!/usr/bin/env bash
# Đo bộ chạy .NET tự viết: chạy lại bộ dò dotnet__* với VIGIL_CLR=native, chấm với cùng đáp án Windows 11 như Wine Mono.
#   bash tests/compat/dotnet.sh <vigil-run> <thư mục Wine Mono> <probes> <đáp án> <đầu ra đã chạy bằng Wine Mono> <score> <thư mục ra>
# Bộ chạy tự viết vẫn cần thư mục Wine Mono vì dùng thư viện lớp (mscorlib.dll...) trong đó.
H=$(realpath "$(dirname "$0")"); R=$1; M=$2; P=$3; W=$4; WM=$5; S=$(realpath "$6"); O=$7
[ -d "$M" ] || { echo "::warning::Không có thư viện lớp .NET ($M): không đo được bộ chạy .NET tự viết"; exit 1; }
net=$(mktemp -d); trap 'rm -rf "$net"' EXIT
for l in a b; do for arch in x64 x86; do mkdir -p "$net/$l/$arch"; cp "$W/$l/$arch"/dotnet__* "$net/$l/$arch/"; done; done # đáp án chỉ gồm phần .NET
rm -rf "$O/vigil-native"
VIGIL_CLR=native VIGIL_MONO=$(realpath "$M") bash "$H/run.sh" "$R" "$P" "$net" "$O/vigil-native" 60
echo "=================== BỘ CHẠY .NET: tự viết (native) và Wine Mono, so với Windows 11"
"$S" "$H/areas.tsv" "$net/a" "$net/b" "$WM" "$O/report-winemono.md" "$O/diff-winemono.txt" "Bộ dò .NET chạy bằng Wine Mono" > /dev/null
"$S" "$H/areas.tsv" "$net/a" "$net/b" "$O/vigil-native" "$O/report-native.md" "$O/diff-native.txt" "BỘ CHẠY .NET TỰ VIẾT" > /dev/null
for b in native winemono; do
    grep '^## ' "$O/report-$b.md"; sed -n '/| Bộ dò/,$p' "$O/report-$b.md"
    [ -z "$GITHUB_STEP_SUMMARY" ] || { grep '^## ' "$O/report-$b.md"; echo; sed -n '/| Bộ dò/,$p' "$O/report-$b.md"; echo; } >> "$GITHUB_STEP_SUMMARY"
done
echo "=================== dòng lệch của bộ chạy tự viết"; head -400 "$O/diff-native.txt"
echo "=================== lỗi in ra khi chạy bộ tự viết"; tail -qn 3 "$O"/vigil-native/*/*.tail 2>/dev/null | grep -a 'vigil\|Unhandled' | sort | uniq -c | sort -rn | head -40
exit 0
