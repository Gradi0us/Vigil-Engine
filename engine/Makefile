# make            bản chạy trên máy này
# make arm64      bản ARM64 Linux (aarch64-linux-gnu-gcc)
# make guest      các EXE thử (x86_64-w64-mingw32-gcc)
# make test       chạy mọi phép thử, trên cả hai bản nếu có qemu-aarch64
OUT    ?= build
# vulkan_core.h và spirv.h lấy từ gói libvulkan-dev, spirv-headers
VKINC  ?= -idirafter /usr/include
CC     ?= gcc
ARMCC  ?= aarch64-linux-gnu-gcc
WCC    ?= x86_64-w64-mingw32-gcc
W32CC  ?= i686-w64-mingw32-gcc
W32CXX ?= i686-w64-mingw32-g++-posix
WCXX   ?= $(shell command -v x86_64-w64-mingw32-g++-posix || echo x86_64-w64-mingw32-g++)
FLAGS   = -std=gnu11 -O2 -g -Wall -Wextra -ffp-contract=off -I../core -MMD -MP
SRC     = main run pe decode interp x87 jit toi_uu dieu_phoi bo_nho nt_core nt_nls nt_nls_tab nt_crt nt_crt_stdio nt_thread nt_seh nt_shared nt_user nt_ban nt_gdi nt_gui screen \
          nt_proc nt_dichvu nt_msi_goi nt_msi_sql nt_msi nt_thieu nt_com expat_parse expat_role expat_tok expat_entropy nt_net nt_snd snd nt_vk $(basename $(wildcard d3d_*.c nt_dxgi.c nt_d3d*.c gl_*.c nt_gl*.c nt_mf*.c mf_*.c nt_dinput.c nt_xaudio.c nt_d2d.c nt_dwrite.c nt_wic.c nt_gdiplus.c nt_wow*.c x86_32*.c jit_*.c nt_them*.c nt_driver*.c nt_ddraw.c nt_msvcp*.c nt_clr*.c clr_*.c nt_omp.c nt_dstorage.c))
SRC += npu
X64     = $(SRC:%=$(OUT)/x64/%.o) $(OUT)/x64/nhip.o
ARM     = $(SRC:%=$(OUT)/arm64/%.o) $(OUT)/arm64/nhip.o
GUEST   = maywin maywin81 maywin10 hello thieu crt r18_runtime files sys threads seh gui khoi cpu toan proc ban com sec dichvu dichvu_scm msi net snd chu dialog hlsl dxgi do mf pad gdip gl ram nhan2 thietbi driver kmdf cuaso2 mang2 xml avi ring misc6 misc7 nls tls0 kin phu that nen64 tusua
VKGUEST = vkinfo vkcube d3d11cube d3d11luong d3d12cube d3d9cube d9 d10 d11 d12 d8 d3dx d2d luoi dstorage ep11 ep12
W32     = tusua_32 loader_32 ordinal_32 d2d_32 sys_32 sec_32 dichvu_32 dichvu_scm_32 net_32 dxgi_32 w32_eh w32_cpp w32_crt w32_gui w32_thr w32_use d9_32 d8_32 d3dx_32 hlsl_32 dialog_32 msi_32 files_32 luoi_32 threads_32 gl_32 gdip_32 chu_32 d10_32 d11_32 d12_32 ep12_32 mf_32 snd_32 com_32 driver_32 # EXE 32 bit, cần gcc-mingw-w64-i686 và g++-mingw-w64-i686

all: $(OUT)/vigil-run

.PHONY: nhan
nhan: $(OUT)/vigil-run $(OUT)/guest/nhan.exe
	python3 -B tests/nhan.py $^

$(OUT)/guest/nhan.exe: tests/nhan.c | $(OUT)/guest
	$(WCC) -std=gnu11 -O2 -Wall -Wextra -static -o $@ $< -ladvapi32 -lsynchronization

INTERP_SRC = tests/interpolation.c nt_d3dc.c d3d_sm5.c d3d_dxil.c d3d_spvopt.c
.PHONY: interpolation interpolation-val
interpolation: $(OUT)/interpolation
	mkdir -p $(OUT)/interp-spv
	python3 -B tests/dxil_thu.py interpolation $(OUT)/interp-spv
	$(OUT)/interpolation $(OUT)/interp-spv dxil
	python3 -B tests/interpolation_edge.py $(OUT)/interp-spv

interpolation-val: interpolation
	set -e; for f in $(OUT)/interp-spv/uv-*.spv; do spirv-val --target-env vulkan1.3 "$$f"; done

$(OUT)/interpolation: $(INTERP_SRC) $(wildcard *.h ../core/*.h)
	mkdir -p $(OUT)
	$(CC) -std=gnu11 -O2 -Wall -Wextra -I. -I../core $(VKINC) -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ $(INTERP_SRC) -lm -lpthread

NET_SRC = tests/net_thu.c d3d_vk.c d3d_bc.c d3d_clip.c bo_nho.c dieu_phoi.c toi_uu.c decode.c ../core/nhip.c
.PHONY: net_thu
net_thu: $(OUT)/net_thu
	VIGIL_VK_WSI=driver $(OUT)/net_thu

$(OUT)/net_thu: $(NET_SRC) nap.inc d3d_fluid.inc d3d_net.inc d3d_net_spv.h $(wildcard *.h ../core/*.h)
	mkdir -p $(OUT)
	$(CC) -std=gnu11 -O2 -Wall -Wextra -I. -I../core $(VKINC) -o $@ $(NET_SRC) -lpthread -ldl -lm
arm64: $(OUT)/vigil-run-arm64
guest: $(GUEST:%=$(OUT)/guest/%.exe)
vkguest: $(VKGUEST:%=$(OUT)/guest/%.exe) # cần libvulkan-dev để có vulkan_core.h

$(OUT)/x64/pe.o $(OUT)/arm64/pe.o $(OUT)/x64/nt_dichvu.o $(OUT)/arm64/nt_dichvu.o: Makefile
# Chỉ bọc bước tạo cửa API của DLL, không đổi đường gọi chung.
$(OUT)/x64/pe.o $(OUT)/arm64/pe.o: FLAGS += -Dnative_stub=svc_native_stub
$(OUT)/x64/nt_dichvu.o $(OUT)/arm64/nt_dichvu.o: FLAGS += -DVIGIL_SVC_BACKENDS
ifneq ($(SVC_X64),)
$(OUT)/x64/nt_dichvu.o $(OUT)/x64/nt_core.o: FLAGS += -DVIGIL_SVC_RUST
endif
ifneq ($(SVC_ARM),)
$(OUT)/arm64/nt_dichvu.o $(OUT)/arm64/nt_core.o: FLAGS += -DVIGIL_SVC_RUST
endif
$(OUT)/vigil-run: $(X64) $(SVC_X64)
	$(CC) -o $@ $^ -lm -lpthread -ldl $(LDX)
$(OUT)/vigil-run-arm64: $(ARM) $(SVC_ARM)
	$(ARMCC) -o $@ $^ -lm -lpthread -ldl $(LDX)
$(OUT)/x64/%.o: %.c | $(OUT)/x64
	$(CC) $(FLAGS) -c $< -o $@
$(OUT)/arm64/%.o: %.c | $(OUT)/arm64
	$(ARMCC) $(FLAGS) $(VKINC) -c $< -o $@
$(OUT)/x64/nhip.o: ../core/nhip.c | $(OUT)/x64
	$(CC) $(FLAGS) -c $< -o $@
$(OUT)/arm64/nhip.o: ../core/nhip.c | $(OUT)/arm64
	$(ARMCC) $(FLAGS) -c $< -o $@

LIBS_thieu   = -nostdlib -Wl,-e,start -lole32 -lkernel32
LIBS_maywin  = -ladvapi32 -lversion -lole32 -lshell32 -lgdi32 -luser32 -luuid
WINDRES ?= x86_64-w64-mingw32-windres
$(OUT)/guest/maywin81.exe $(OUT)/guest/maywin10.exe: $(OUT)/guest/maywin%.exe: guest/maywin.c guest/maywin%.manifest | $(OUT)/guest
	printf '1 24 "guest/maywin$*.manifest"\n' | $(WINDRES) -J rc -O coff -o $@.o
	$(WCC) -O2 -static -s -o $@ $< $@.o $(LIBS_maywin)
LIBS_loader  = -luser32
LIBS_sys     = -lole32 -lshell32 -lshlwapi -lpsapi -luuid
LIBS_threads = -lsynchronization
LIBS_gui     = -mwindows -lgdi32 -luser32 -lwinmm
LIBS_ban     = -mwindows -lgdi32 -luser32
LIBS_phu     = -lgdi32 -luser32
LIBS_khoi    = -mwindows -lgdi32 -luser32 -lwinmm
LIBS_com     = -loleaut32 -lole32 -luuid -lshlwapi -lrpcrt4
LIBS_sec     = -lbcrypt -lcrypt32 -ladvapi32
LIBS_dichvu  = -ladvapi32
LIBS_msi = -lmsi -ladvapi32
LIBS_nen64   = -lauthz -ladvapi32
LIBS_that    = -lws2_32 -lgdi32 -luser32 -ladvapi32 -lsynchronization
LIBS_net     = -lws2_32 -lmswsock -liphlpapi -ldnsapi -lwinhttp -lwininet
LIBS_snd     = -lole32 -ldsound -lwinmm -luuid
LIBS_chu     = -mwindows -lgdi32 -luser32
LIBS_dialog  = -mwindows -lgdi32 -luser32 -lcomctl32 -lcomdlg32
LIBS_vkinfo  = -idirafter /usr/include
LIBS_vkcube  = -mwindows -idirafter /usr/include
LIBS_d3d11cube = -mwindows -ld3d11 -ldxgi -ldxguid -luuid
LIBS_d3d11luong = -mwindows -ld3d11 -ldxgi -ldxguid -luuid
LIBS_d3d12cube = -mwindows -ld3d12 -ldxgi -ldxguid -luuid
LIBS_d3d9cube = -mwindows -ld3d9
LIBS_d9      = -mwindows -ld3d9 -luuid -ldxguid
LIBS_mf      = -lmfplat -lmfreadwrite -lmfuuid -lole32 -luuid
LIBS_pad     = -ldinput8 -ldxguid -luuid -lole32 -lwinmm -lxinput -lgdi32
LIBS_gdip    = -lgdiplus -lole32 -lgdi32
LIBS_gl      = -lopengl32 -lgdi32
LIBS_d8      = -mwindows -ldxguid -luuid
LIBS_d3dx    = -ld3d9 -lgdi32 -luser32
LIBS_d2d     = -lwindowscodecs -ld2d1 -ldwrite -ld3d11 -ldxgi -ldxguid -lole32 -loleaut32 -luuid -lgdi32
LIBS_do      = -lwinmm
LIBS_ram     = -lpsapi
LIBS_kmdf    = -ladvapi32
LIBS_driver  = -ladvapi32 -lpsapi -lntdll
LIBS_thietbi = -lsetupapi -lcfgmgr32 -lws2_32 -lntdll -lpsapi -lole32 -loleaut32 -lwbemuuid
LIBS_nhan2   = -ladvapi32
LIBS_cuaso2  = -w -loleaut32 -lole32 -lshlwapi -lshell32 -lpropsys -lcomctl32 -lgdi32 -luser32 -luuid
LIBS_mang2   = -lws2_32 -lwinhttp -lcrypt32 -lsecur32 -liphlpapi -ldnsapi -lwinmm -lbcrypt -lncrypt -lmsacm32
LIBS_ring = -lavrt -luser32
LIBS_misc6 = -lole32 -lshlwapi -lws2_32
LIBS_misc7 = -lcredui -lcrypt32 -lbcrypt -lrpcrt4 -lurlmon -lwintrust
LIBS_avi     = -lavifil32 -lmsvfw32 -lgdi32
LIBS_xml     = -lxmllite -lole32
LIBS_luoi    = -ld3d9
LIBS_dstorage = -ld3d12 -ldxguid -luuid -lpsapi
LIBS_d10     = -ld3d10 -ldxgi -ldxguid -luuid
LIBS_d11     = -mwindows -ld3d11 -ldxgi -ldxguid -luuid
LIBS_d12     = -ld3d12 -ldxgi -ldxguid -luuid
LIBS_dxgi    = -ldxgi -ldxguid -luuid -lgdi32 -luser32
LIBS_hlsl    = -ld3d11 -ld3dcompiler_47 -ldxguid -luuid
$(OUT)/guest/r18_runtime.exe: tests/r18_runtime.c | $(OUT)/guest
	$(WCC) -std=gnu11 -O2 -Wall -Wextra -static -s -o $@ $<
$(OUT)/guest/dichvu_scm.exe: tests/dichvu_scm.c | $(OUT)/guest
	$(WCC) -O2 -static -s -o $@ $< -ladvapi32 -lcrypt32 -lwinmm -lmsi
$(OUT)/guest/dichvu_scm_32.exe: tests/dichvu_scm.c | $(OUT)/guest
	$(W32CC) -O2 -static -s -o $@ $< -ladvapi32 -lcrypt32 -lwinmm -lmsi
$(OUT)/guest/%.exe: guest/%.c | $(OUT)/guest
	$(WCC) -O2 -static -s -o $@ $< $(LIBS_$*)
$(OUT)/guest/d8.exe $(OUT)/guest/d9.exe $(OUT)/guest/d8_32.exe $(OUT)/guest/d9_32.exe: guest/ff_compare.h
$(OUT)/guest/d12.exe: tests/nap_d12.inc
$(OUT)/guest/d11.exe $(OUT)/guest/d12.exe: guest/canh_thu.h
$(OUT)/guest/%.exe: guest/%.cpp | $(OUT)/guest
	$(WCXX) -O2 -static -s -o $@ $< $(LIBS_$*)
# driver mẫu .sys (ứng dụng tự viết, chạy trong máy chủ driver của engine); thieu.sys gọi một hàm nhân mà engine không có
$(OUT)/guest/driver.exe: guest/driver.c guest/driver/mau.h $(OUT)/guest/mau.sys $(OUT)/guest/thieu.sys | $(OUT)/guest
	$(WCC) -O2 -static -s -o $@ $< $(LIBS_driver)
$(OUT)/guest/mau.sys: guest/driver/mau.c guest/driver/mau.h | $(OUT)/guest
	$(SYSCC) -o $@ $< $(SYSLIB)
$(OUT)/guest/thieu.sys: guest/driver/mau.c guest/driver/mau.h | $(OUT)/guest
	$(SYSCC) -DTHIEU -o $@ $< $(SYSLIB)
$(OUT)/guest/kmdf.exe: guest/kmdf.c guest/driver/mau.h guest/driver/kmdf.c tests/r18_driver.inc | $(OUT)/guest
	printf 'LIBRARY WDFLDR.SYS\nEXPORTS\nWdfVersionBind\nWdfVersionUnbind\n' > $(OUT)/guest/wdfldr.def
	x86_64-w64-mingw32-dlltool -d $(OUT)/guest/wdfldr.def -l $(OUT)/guest/libwdfldr.a
	$(SYSCC) -o $(OUT)/guest/kmdf.sys guest/driver/kmdf.c $(OUT)/guest/libwdfldr.a $(SYSLIB)
	$(SYSCC) -DFN_COUNT=396 -o $(OUT)/guest/kmdf9.sys guest/driver/kmdf.c $(OUT)/guest/libwdfldr.a $(SYSLIB)
	$(WCC) -O2 -static -s -o $@ $< $(LIBS_kmdf)
SYSCC = $(WCC) -O2 -Wall -Wno-multichar -Wno-unknown-pragmas -Wno-array-bounds -isystem /usr/x86_64-w64-mingw32/include/ddk -shared -nostdlib -s -Wl,--subsystem,native,--entry,DriverEntry,--image-base,0x140000000,--dynamicbase,--exclude-all-symbols
SYSLIB = -lntoskrnl -lhal -lgcc
$(OUT)/guest/driver_32.exe: $(OUT)/guest/driver.exe
w32: $(W32:%=$(OUT)/guest/%.exe)
$(OUT)/guest/w32_eh.exe: guest/w32_eh.cpp guest/msvc/eh32.sh | $(OUT)/guest
	sh guest/msvc/eh32.sh $@
$(OUT)/guest/w32_cpp.exe: guest/w32_cpp.c | $(OUT)/guest
	$(W32CC) -O2 -static -s -o $@ $<
$(OUT)/guest/w32_crt.exe: guest/w32_crt.c | $(OUT)/guest
	$(W32CC) -O2 -static -s -o $@ $<
$(OUT)/guest/w32_gui.exe: guest/w32_gui.c | $(OUT)/guest
	$(W32CC) -O2 -static -s -o $@ $< -mwindows
$(OUT)/guest/w32_thr.exe: guest/w32_thr.cpp | $(OUT)/guest
	$(W32CXX) -O2 -static -s -o $@ $<
# cùng bài thử với bản 64 bit, dựng thành 32 bit
$(OUT)/guest/tusua_32.exe: guest/tusua.c | $(OUT)/guest
	$(W32CC) -O2 -static -s -o $@ $<
$(OUT)/guest/%_32.exe: guest/%.cpp | $(OUT)/guest
	$(W32CXX) -std=c++17 -O2 -static -s -o $@ $< $(LIBS_$*)
$(OUT)/guest/%_32.exe: guest/%.c | $(OUT)/guest
	$(W32CC) -O2 -static -s -o $@ $< $(LIBS_$*)
$(OUT)/guest/w32_use.exe: guest/w32_use.c guest/w32_dll.c | $(OUT)/guest
	$(W32CC) -O2 -shared -static-libgcc -s -o $(OUT)/guest/w32_a.dll guest/w32_dll.c -Wl,--out-implib,$(OUT)/guest/libw32_a.a
	cp $(OUT)/guest/w32_a.dll $(OUT)/guest/w32_b.dll
	$(W32CC) -O2 -static -s -o $@ $< $(OUT)/guest/libw32_a.a
$(OUT)/guest/tls0.exe: guest/tls0.c guest/w32_dll.c | $(OUT)/guest
	$(WCC) -O2 -shared -static-libgcc -s -o $(OUT)/guest/tls0_a.dll guest/w32_dll.c -Wl,--out-implib,$(OUT)/guest/libtls0_a.a
	$(WCC) -O2 -Wall -Wextra -static -s -o $@ $< $(OUT)/guest/libtls0_a.a
# EXE dựng theo kiểu MSVC (bảng SEH, C++ EH, TLS của Visual C++), bằng clang và lld-link
$(OUT)/guest/msvc.exe: guest/msvc.cpp guest/msvc/msvc_crt.def guest/msvc/msvc_vc.def guest/msvc/msvc_k32.def | $(OUT)/guest
	for k in crt vc k32; do x86_64-w64-mingw32-dlltool -d guest/msvc/msvc_$$k.def -l $(OUT)/guest/msvc_$$k.lib || exit 1; done
	clang --target=x86_64-pc-windows-msvc -O1 -fexceptions -fcxx-exceptions -fms-extensions -c $< -o $(OUT)/guest/msvc.obj
	lld-link /entry:start /subsystem:console /nodefaultlib /out:$@ $(OUT)/guest/msvc.obj $(OUT)/guest/msvc_crt.lib $(OUT)/guest/msvc_vc.lib $(OUT)/guest/msvc_k32.lib
# EXE thử thư viện C++ của Visual C++ (msvcp140, concrt140, vcomp140)
$(OUT)/guest/msvcp.exe: guest/msvcp.cpp guest/msvc/thu.sh | $(OUT)/guest
	mkdir -p $(OUT)/guest/tam && sh guest/msvc/thu.sh $(OUT)/guest/tam $@
$(OUT)/x64 $(OUT)/arm64 $(OUT)/guest:
	mkdir -p $@

test: all arm64 guest vkguest w32 $(OUT)/guest/msvc.exe $(OUT)/guest/msvcp.exe
	sh tests/run.sh

clean:
	rm -rf ./build
.PHONY: all arm64 guest vkguest w32 test clean
-include $(wildcard $(OUT)/x64/*.d $(OUT)/arm64/*.d)
