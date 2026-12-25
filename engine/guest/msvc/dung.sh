#!/bin/sh
# Dựng msvcp140.dll và concrt140.dll của engine rồi viết thành nt_msvcp_anh.c. Chỉ cần khi sửa mã ở thư mục này; bản đã dựng nằm sẵn trong cây.
#   sh dung.sh <thư mục tạm> <tệp .c ra>
set -e
here=$(cd "$(dirname "$0")" && pwd); tmp=$1; out=$2
K32="AcquireSRWLockExclusive AcquireSRWLockShared CloseHandle CloseThreadpoolWork CreateEventA CreateThreadpoolWork FormatMessageA GetCurrentThread GetCurrentThreadId GetExitCodeThread GetNativeSystemInfo GetStringTypeW GetSystemTimePreciseAsFileTime GetTickCount64 QueryPerformanceCounter QueryPerformanceFrequency RaiseException ReleaseSRWLockExclusive ReleaseSRWLockShared ResetEvent RtlPcToFileHeader SetEvent SetLastError Sleep SleepConditionVariableSRW SubmitThreadpoolWork SwitchToThread TlsAlloc TlsGetValue TlsSetValue TryAcquireSRWLockExclusive TryAcquireSRWLockShared TrySubmitThreadpoolCallback WaitForSingleObject WaitForThreadpoolWorkCallbacks WaitOnAddress WakeAllConditionVariable WakeByAddressAll WakeByAddressSingle WakeConditionVariable"
CRT="__acrt_iob_func __pctype_func _beginthreadex _endthreadex _errno _fseeki64 _fsopen __stdio_common_vsprintf _strtoi64 _strtoui64 _wfsopen abort calloc cosh exp fabs fclose fflush fgetc fgetwc fputc fputwc free fwrite ldexp lgamma localeconv malloc rand_s realloc setlocale sinh strftime strtod strtof sqrt tgamma terminate towlower towupper ungetc ungetwc memcpy memmove pow memset memcmp memchr"
VC="_CxxThrowException __CxxFrameHandler3 __current_exception __std_exception_copy __std_exception_destroy __uncaught_exceptions __std_terminate"
def() { { echo "LIBRARY $1"; echo EXPORTS; for s in $3; do echo "$s"; done; } > "$tmp/$2.def"; llvm-dlltool -m i386:x86-64 -d "$tmp/$2.def" -l "$tmp/$2.lib"; }
CPP="?__ExceptionPtrCreate@@YAXPEAX@Z ?__ExceptionPtrDestroy@@YAXPEAX@Z ?__ExceptionPtrCurrentException@@YAXPEAX@Z ?__ExceptionPtrRethrow@@YAXPEBX@Z ?__ExceptionPtrToBool@@YA_NPEBX@Z ?__ExceptionPtrCopy@@YAXPEAXPEBX@Z"
def msvcp140.dll cpp "$CPP"; def kernel32.dll k32 "$K32"; def ucrtbase.dll crt "$CRT"; def vcruntime140.dll vc "$VC"
for d in msvcp140:cpp140 concrt140:conc140; do
    name=${d%%:*}; src=${d##*:}; [ -f "$here/$src.cpp" ] || continue
    clang --target=x86_64-pc-windows-msvc -std=c++17 -O2 -fexceptions -fcxx-exceptions -fms-extensions -fno-threadsafe-statics -c "$here/$src.cpp" -o "$tmp/$src.obj"
    lld-link /dll /entry:DllMain140 /nodefaultlib /timestamp:0 /opt:ref /opt:icf /noimplib /out:"$tmp/$name.dll" "$tmp/$src.obj" $([ $name = msvcp140 ] || echo "$tmp/cpp.lib") "$tmp/k32.lib" "$tmp/crt.lib" "$tmp/vc.lib"
done
# DLL vệ tinh chỉ chuyển tiếp sang bản tích hợp, gọi bằng tên riêng vgcpp140: chương trình có thể kèm msvcp140.dll của nó mà thiếu DLL vệ tinh
echo 'int pad = 1; int *keep = &pad;' | clang --target=x86_64-pc-windows-msvc -x c -c - -o "$tmp/pad.obj"
names() { llvm-readobj --coff-exports "$tmp/msvcp140.dll" | sed -n 's/^ *Name: //p' | grep -E "$1"; }
sat() { { echo "/dll"; echo "/noentry"; echo "/nodefaultlib"; echo "/noimplib"; echo "/timestamp:0"; echo "/machine:x64"; echo "/out:$tmp/$1.dll"; names "$2" | while read -r n; do echo "\"/export:$n=vgcpp140.$n\""; done; } > "$tmp/$1.rsp"; lld-link "@$tmp/$1.rsp" /include:keep "$tmp/pad.obj"; }
sat msvcp140_1 '^_(Una|A)ligned_'; sat msvcp140_2 '^__std_smf_'; sat msvcp140_atomic_wait '^__std_'; sat msvcp140_codecvt_ids '^\?id@\?\$codecvt@_[SU]'
# Visual C++ 2010-2013: chỉ chuyển tiếp hàm có chữ ký y hệt và không đụng tới cách xếp đối tượng STL (iostream, locale, thread của các bản đó xếp khác 140)
cu() { sat "$1" '^\?(_Syserror_map|_Xlength_error|_Xout_of_range|_Xinvalid_argument|_Xoverflow_error|_Xruntime_error|_Xbad_alloc|_Xbad_function_call|_Xregex_error|_Random_device|uncaught_exception|_Debug_message)@std@@|^\?__ExceptionPtr|^\?\?[01]_Lockit@std@@|^\?_Lockit_[cd]tor@_Lockit@std@@'
    echo '"/export:?_Winerror_map@std@@YAPEBDH@Z=vgcpp140.vg_winerror_text"' >> "$tmp/$1.rsp"; lld-link "@$tmp/$1.rsp" "$tmp/pad.obj"; }
cu msvcp120; cu msvcp110; cu msvcp100
python3 "$here/thanh_c.py" "$out" "$tmp/msvcp140.dll" "$tmp/concrt140.dll" "$tmp/msvcp140_1.dll" "$tmp/msvcp140_2.dll" "$tmp/msvcp140_atomic_wait.dll" "$tmp/msvcp140_codecvt_ids.dll" "$tmp/msvcp120.dll" "$tmp/msvcp110.dll" "$tmp/msvcp100.dll"
