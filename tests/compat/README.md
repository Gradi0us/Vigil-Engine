# Bài đo tương thích với Windows 11

## Điểm tương thích được tính thế nào

Mỗi bộ dò trong `probes/` là một chương trình Windows chỉ in sự thật (giá trị trả về, mã lỗi, điểm ảnh đọc lại).
Cùng một EXE chạy hai lượt trên Windows 11 thật (máy `windows-11-arm` của GitHub, chạy x64 và x86 qua bộ giả lập của
Microsoft, đồ hoạ WARP) rồi chạy trên Vigil Engine (ARM64 thật, đồ hoạ lavapipe).

- Một dòng đạt khi Vigil in giống hệt Windows 11. Dòng nào hai lượt Windows đã khác nhau thì bỏ.
- Điểm của một khu = số dòng đạt / tổng số dòng của khu.
- Điểm một kiến trúc = trung bình các khu theo trọng số trong `areas.tsv`.
- Điểm chung = 70% x64 + 30% x86.

Đây là tỉ lệ khớp hành vi trên bộ dò này, **không phải** tỉ lệ game chạy được. Không đo: tốc độ khung hình, GPU của điện
thoại, game cần chống gian lận hay DRM ở mức driver (engine không vượt qua các lớp đó), và những phần máy chạy đáp án
không có (loa, tay cầm, GPU rời, driver Vulkan của Windows).

## Bộ chạy .NET tự viết

Bộ dò `dotnet__*` chạy hai lần: bằng Wine Mono (tính vào điểm qua `dotnet__basic`, các bộ dò .NET còn lại ở khu
`dotnet_lib` có trọng số 0) và bằng bộ chạy viết riêng (`VIGIL_CLR=native`). `dotnet.sh` chấm cả hai với cùng đáp án
Windows 11, theo số dòng đúng, in ở nhật ký dưới tiêu đề "BỘ CHẠY .NET TỰ VIẾT" và ghi vào `report-native.md`,
`diff-native.txt`, `report-winemono.md`, `diff-winemono.txt`. Phần này không đổi điểm chung.

Bộ dò .NET phải dịch được bằng csc của .NET Framework 4 (C# 5), chỉ dùng mscorlib, System và System.Core.

## Chạy lại

Đẩy lên nhánh `dev` hoặc chạy tay workflow `compat`. Kết quả ở phần Summary và tệp `vigil` của lượt chạy.

Trên máy Windows 11 có Visual Studio (lấy đáp án trên máy thật có GPU và loa):

```powershell
pwsh tests/compat/build.ps1 -Arch x64 -Out out/probes
pwsh -File tests/compat/build.ps1 -Arch x86 -Out out/probes
pwsh tests/compat/run.ps1 -Probes out/probes -Out out/win11/a
pwsh tests/compat/run.ps1 -Probes out/probes -Out out/win11/b
```
