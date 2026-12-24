#!/bin/sh
# Dựng EXE thử của msvcp140, concrt140, vcomp140: sh guest/msvc/thu.sh <thư mục tạm> <msvcp.exe ra>. Tên nhập lấy từ chính tệp .obj nên không phải kê tay.
set -e
here=$(cd "$(dirname "$0")" && pwd); tmp=$1; out=$2
clang --target=x86_64-pc-windows-msvc -O1 -fexceptions -fcxx-exceptions -fms-extensions -Wno-inconsistent-dllimport -c "$here/../msvcp.cpp" -o "$tmp/msvcp.obj"
imp() { llvm-nm "$tmp/msvcp.obj" | sed -n 's/^.* U \(__imp_\)\{0,1\}//p' | sort -u | grep -E "$1" | { [ -n "$2" ] && grep -vE "$2" || cat; }; }
lib() { { echo "LIBRARY $1.dll"; echo EXPORTS; cat; } > "$tmp/$1.def"; llvm-dlltool -m i386:x86-64 -d "$tmp/$1.def" -l "$tmp/t_$1.lib"; }
SYS='^(GetModuleHandleA|GetProcAddress|WaitForSingleObject|CloseHandle|Sleep|GetCurrentThreadId)$'; CRT='^(printf|_configure_narrow_argv|memcpy|strcmp|exit|malloc|free|fflush|_beginthreadex)$'; CPP='^(\?|_(Mtx|Cnd|Thrd|Xtime|Query)_)'
imp "$SYS" | lib kernel32; { imp "$CRT"; echo memcmp; } | lib ucrtbase; printf '%s\n' __CxxFrameHandler3 _CxxThrowException __std_terminate | lib vcruntime140
imp "$CPP" '@Concurrency@@' | lib msvcp140; imp '@Concurrency@@' | lib concrt140; imp '^_?_?(vcomp|omp_)' | lib vcomp140; imp '^__std_atomic' | lib msvcp140_atomic_wait; imp '^__std_smf' | lib msvcp140_2
lld-link /entry:start /subsystem:console /nodefaultlib /out:"$out" "$tmp/msvcp.obj" "$tmp"/t_*.lib
