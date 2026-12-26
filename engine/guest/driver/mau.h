// Mã điều khiển của driver mẫu, dùng chung giữa mau.c (.sys) và guest/driver.c
#define MA(n, how) CTL_CODE(0x8000, 0x800 + (n), how, FILE_ANY_ACCESS)
#define M_XOR      MA(0, METHOD_BUFFERED)       // đảo bit từng byte
#define M_OUT      MA(1, METHOD_OUT_DIRECT)     // vào u32 v, ra: từng byte v+i
#define M_IN       MA(2, METHOD_IN_DIRECT)      // cộng mọi byte của cả hai vùng, trả qua SystemBuffer? không: qua M_LAST
#define M_LAST     MA(3, METHOD_BUFFERED)
#define M_NEITHER  MA(4, METHOD_NEITHER)        // ra[i] = vào[i] + 1
#define M_PEND     MA(5, METHOD_BUFFERED)       // treo trong IO_CSQ tới khi có M_KICK
#define M_KICK     MA(6, METHOD_BUFFERED)       // vào u32: xong một yêu cầu đang treo với số này; ra u32: số còn treo
#define M_TIMER    MA(7, METHOD_BUFFERED)       // vào u32 ms: hẹn giờ rồi xong trong DPC
#define M_WORK     MA(8, METHOD_BUFFERED)       // xong trong work item
#define M_EVENT    MA(9, METHOD_BUFFERED)       // vào HANDLE của event
#define M_SET      MA(10, METHOD_BUFFERED)      // bật event đó từ work item
#define M_CRASH    MA(11, METHOD_BUFFERED)      // ghi vào địa chỉ 0
#define M_MSR      MA(12, METHOD_BUFFERED)      // RDMSR
#define M_BSOD     MA(13, METHOD_BUFFERED)
#define M_SELF     MA(14, METHOD_BUFFERED)      // tự kiểm trong nhân: ra u32 số phép thử, u32 dòng sai đầu tiên
#define M_STAT     MA(15, METHOD_BUFFERED)      // ra Stat
#define M_NAME     MA(16, METHOD_BUFFERED)      // ra: phần tên sau tên thiết bị
#define M_FAIL     MA(17, METHOD_BUFFERED)      // vào u32: trả đúng NTSTATUS này
#define M_RIGHTS   CTL_CODE(0x8000, 0x900, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define M_WARN     MA(18, METHOD_BUFFERED)      // STATUS_BUFFER_OVERFLOW, ghi đầy vùng ra
#define M_FORGET   MA(19, METHOD_BUFFERED)      // treo mà không ai hoàn thành hay hủy được
typedef struct { unsigned int create, cleanup, close, cancelled, pid, unused[2], queued; } Stat;
