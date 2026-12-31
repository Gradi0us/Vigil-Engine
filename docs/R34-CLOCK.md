# R34 | Khởi tạo tiến trình, bộ đếm và lịch Windows

> [Cập nhật R34 ngày 31/12/2026](R34-DIRECT-PLAY.md) · B2 đã chạy lại trên Vivo. Cả hai biến thể đạt 72/72 kiểm tra trên mỗi kiến trúc x86 và x64.

## Đối chứng

Hai chương trình tự kiểm tra riêng, cùng nguồn C11, chạy trong tiến trình mới trên máy Windows. Mỗi kiến trúc đạt 72/72 kiểm tra trong lượt đối chứng đầu. Chương trình chỉ thay đổi cờ báo lỗi tạm thời của luồng hiện tại rồi khôi phục, không đổi giờ hệ thống, không đọc thư mục game và không truy cập mạng.

| Số đo | x64 | x86 |
|---|---:|---:|
| GetProcessTimes với handle NULL | FALSE, lỗi 6 | FALSE, lỗi 6 |
| GetSystemTimePreciseAsFileTime | Có | Có |
| Bias trả về, phút | −420 | −420 |
| Tần số QPC, Hz | 10.000.000 | 10.000.000 |
| Sleep(60) đo bằng QPC, ms | 68 | 61 |
| Cùng lần chờ đo bằng GetTickCount64, ms | 62 | 62 |
| Eastern Standard Time năm 2006, tháng bắt đầu/kết thúc DST | 4/10 | 4/10 |
| Eastern Standard Time năm 2007, tháng bắt đầu/kết thúc DST | 3/11 | 3/11 |

Tần số, múi giờ hiện tại và thời gian chờ là số đo của máy đối chứng. Bài thử kiểm tra tính nhất quán, không yêu cầu điện thoại lặp lại chính xác các số đo đó. Tránh đổi giờ hay cho máy ngủ giữa lượt. Trường hợp đổi giờ mùa hè lặp lại một giờ được tách khỏi kiểm tra vòng khứ hồi với múi giờ xác định.

## A2 trên Vivo và bản sửa R34

Cả hai kiến trúc trượt cùng 5/72 kiểm tra trong A2. Bằng chứng nằm tại `D:\Vivo\docs\R34\clock\A2-x64\results.json` và `A2-x86\results.json`. Mã ứng dụng Engine là `cc8b422e2683a378ac335f58fe3e4bd075f608a53a6d3f9551fda37dd7e1e30a`. Các mục dưới đây mô tả bản sửa trong mã nguồn. Để xác nhận trên Vivo cần dựng lại và chạy cùng hai EXE đối chứng.

| Kiểm tra thất bại | Kết quả A2 | Thay đổi R34 |
|---|---|---|
| GetProcessTimes(NULL) | Thành công dù lỗi cuối bằng 6 | Dùng chung kiểm tra quyền truy vấn của GetProcessId. Giữ tham chiếu tiến trình từ lúc kiểm tra đến khi đọc xong thời điểm tạo và thoát. |
| GetThreadErrorMode sau khi đặt | Không trả về giá trị đã đặt | Lưu riêng theo luồng. Loại các cờ ngoài 0x8003 trước khi sửa bộ nhớ đầu ra. |
| GetTimeZoneInformationForYear 2006 và 2007 | Cả hai trả −420, không có mốc DST | Tra cứu theo khóa Windows và năm, giữ nguyên hai tên do caller cung cấp. |
| SystemTimeToTzSpecificLocalTimeEx tháng 3/2006 | Giờ sai trước khi đổi luật DST | Hai hàm Ex trong nt_core_more.h trước đây gọi hàm thường làm mất khóa. Đã truyền loại cấu trúc đến st_shift để chọn quy tắc trước khi chuyển đổi. |

Bảng chỉ chứa các mốc thay đổi, không đọc ổ đĩa và không nằm trên đường QueryPerformanceCounter. Trên Windows, bộ đối chứng C độc lập đã so sánh phần tính lịch của engine với 141 vùng từ 1900 đến 2101, cả chế độ động và chế độ cố định. Đạt 56.964/56.964 lần đối chiếu độ lệch và ngày chuyển mùa, cùng 60.912/60.912 lần đổi UTC sang giờ địa phương lúc 12 giờ ngày 15 từng tháng trong giai đoạn 2000–2035. Bằng chứng tại `D:\Vivo\docs\R34\clock\check_zones.txt`. Trình thử MSVC dùng /wd4146 vì phép trừ unsigned trong hàm lịch cũ. NDK Clang kiểm tra cú pháp ARM64 của nt_core.c và nt_proc.c thành công.

Giới hạn còn lại gồm thời điểm ngay sát chuyển mùa, quy tắc mới sau khi Windows cập nhật, chuỗi tên múi giờ đã bản địa hóa và chuyển đổi ngược tại giờ trùng. Không có bằng chứng các lỗi này gây Genshin thoát 0x8FD.

## Tái tạo dữ liệu lịch

Chạy Python 3 trên Windows và so sánh đầu ra với đoạn khai báo từ zone_dates đến hết zone_keys trong `engine/nt_time_rules.inc`. Chỉ thay đoạn này sau khi kiểm tra thay đổi dữ liệu và chạy lại đối chứng. Các vùng không có khoảng lịch sử được lấy mẫu một lần. Khóa, độ lệch và ngày chuyển mùa đều lấy từ API công khai.

```python
import ctypes as c, struct
k=c.WinDLL('kernel32',use_last_error=True)
adv=c.WinDLL('advapi32',use_last_error=True)
T=c.c_ubyte*172
D=c.c_ubyte*432
def compact(t):
    x=struct.unpack_from('<l64x8Hl64x8Hl',bytes(t))
    return (x[0],x[9],x[18],x[1:9],x[10:18])
def years(d):
    a,b=c.c_ulong(),c.c_ulong()
    r=adv.GetDynamicTimeZoneInformationEffectiveYears(d,c.byref(a),c.byref(b))
    if r==2: return [2026]
    assert r==0,r
    return list(range(a.value,b.value+1))
allz={}
base={}
for n in range(500):
    d=D()
    r=adv.EnumDynamicTimeZoneInformation(n,d)
    if r==259: break
    assert not r
    key=bytes(d[172:428]).decode('utf-16-le',errors='surrogatepass').split('\x00')[0]
    rules={}
    for y in years(d):
        t=T()
        assert k.GetTimeZoneInformationForYear(y,d,t),key
        rule=compact(t)
        if not rules or rule!=list(rules.values())[-1]: rules[y]=rule
    allz[key]=rules
    d[428]=1
    t=T()
    assert k.GetTimeZoneInformationForYear(2026,d,t)
    base[key]=compact(t)

names=sorted(allz,key=str.lower)
changes=[]
keys=[]
dates=[]
def date_index(st):
    if st not in dates: dates.append(st)
    return dates.index(st)
for name in names:
    byyear=allz[name]
    start=len(changes)
    for y,r in byyear.items():
        b,s,d,std,dst=r
        changes.append((y,b,s,d,date_index(std),date_index(dst)))
    idx=len(changes)-start
    if base[name] in byyear.values():
        pos=list(byyear.values()).index(base[name])
    else:
        b,s,d,std,dst=base[name]
        pos=idx
        changes.append((0,b,s,d,date_index(std),date_index(dst)))
    keys.append((name,start,idx,start+pos))
assert len(dates)<256
lines=['// Public Win32 calendar values measured on the reference system. The',
       '// key table indexes a contiguous range of changes and the fixed rule.',
       '// Only numeric dates and offsets are stored. Strings stay with callers.',
       'static const St zone_dates[] = {']
for i in range(0,len(dates),3): lines.append('    '+' '.join('{'+','.join(map(str,t))+'},' for t in dates[i:i+3]))
lines+=['};','typedef struct { u16 first_year; i16 bias, standard_bias, daylight_bias; u8 standard, daylight; } ZoneRule;',
       'static const ZoneRule zone_rules[] = {']
for i in range(0,len(changes),3): lines.append('    '+' '.join('{'+','.join(map(str,t))+'},' for t in changes[i:i+3]))
lines+=['};','typedef struct { char key[32]; u16 start, count, fixed; } ZoneKey;', 'static const ZoneKey zone_keys[] = {']
for name,start,count,idx in keys:
    assert name.isascii() and len(name)<32
    lines.append('    {"%s", %s, %s, %s},'%(name,start,count,idx))
lines+=['};']
print('\n'.join(lines))
```

## Chạy lại

Từ gốc kho mã, dùng đường dẫn đầu ra mới. Bản dựng dùng MSVC, liên kết CRT tĩnh và coi cảnh báo là lỗi.

```powershell
.\tools\build_r34_clock.cmd D:\Vivo\docs\R34\clock-next
D:\Vivo\docs\R34\clock-next\x64\r34_clock_x64.exe
D:\Vivo\docs\R34\clock-next\x86\r34_clock_x86.exe
```

Đầu ra tham chiếu gốc nằm trong `D:\Vivo\docs\R34\clock\x64` và `D:\Vivo\docs\R34\clock\x86`, mỗi thư mục có EXE và baseline.txt. Trên mỗi kiến trúc cần chạy đúng EXE tương ứng, lưu dòng FAIL, tổng số kiểm tra và mã kết thúc. Một lượt đạt phải có mã 0, dòng tổng kết đúng kiến trúc và errors=0. Nếu thiếu precise hoặc cặp Ex, xem thêm dòng wall và lỗi resolve. Các kiểm tra có điều kiện có thể làm thay đổi số lượng.

Bộ thử bổ sung mốc 1601, 1970, năm nhuận 2000, ranh giới 2038, ngày 29/2/2100 sai, FILETIME có bit cao nhất, múi giờ +05:45 qua năm mới và mốc đổi giờ mùa xuân cụ thể. Phép thử QPC kiểm tra thứ tự liên tiếp và khoảng chờ. Nó không đo FPS hay độ ổn định 15 phút.
