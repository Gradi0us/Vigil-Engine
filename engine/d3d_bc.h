// Ảnh nén BC1 tới BC7 cho GPU không đọc được chúng. Xem đầu tệp d3d_bc.c.
#pragma once
#include "d3d.h"
#include <stdio.h>
bool bc_is(VkFormat f);
u32 bc_bytes(VkFormat f);                          // byte một khối 4x4
VkFormat bc_plain(VkFormat f);                     // định dạng không nén tương ứng: R8G8B8A8, R8, R8G8, R16G16B16A16F
u32 bc_texel(VkFormat f);                          // byte một điểm của định dạng đó
void bc_block(VkFormat f, const u8 *s, u8 *out);   // mở một khối: 16 điểm liền nhau, out đủ 16 * bc_texel byte
void bc_decode(VkFormat f, const u8 *s, u64 row, u32 w, u32 h, u8 *d, u64 drow, int threads); // đường CPU

// ---- lớp nằm trong bảng hàm Vulkan của Dev ----
void bc_install(Dev *d);                           // d3d_vk.c gọi khi đã nạp xong hàm và d->bc sai
void bc_lane(int lane);                            // luồng này sắp ghi lệnh cho hàng đợi số mấy (0 tới 3): mỗi hàng một vùng tạm, vì hai hàng chạy song song
typedef struct { VkImageFormatListCreateInfo l; VkFormat f[16]; } BcList;
bool bc_image_info(const Dev *d, VkImageCreateInfo *i, BcList *keep); // đổi mô tả ảnh BC sang dạng sẽ tạo thật. false: không phải ảnh BC, hoặc GPU đọc được
void bc_stats(u64 out[6]);                         // ảnh, byte ảnh thật, byte bản gốc giữ kèm, lượt mở, khối đã mở, lần đọc ngược hụt
VkResult bc_initial(Dev *d, const VkImageCreateInfo *i, VkImage *out, bool fixed, const GInit *init);

VkResult bc_image12(Dev *d, const VkImageCreateInfo *i, VkImage *out);
void bc_pressure(bool high);
void bc_file_report(FILE *f);
void bc_retire(VkCommandBuffer cb);
typedef struct { VkQueryPool pool; u32 at; } LoadStamp;
LoadStamp load_begin(VkCommandBuffer cb, unsigned key, u64 pixels);
u64 load_cost(VkCommandBuffer cb);
void load_sample(void);
void load_end(VkCommandBuffer cb, LoadStamp stamp);
void load_peak(unsigned lists, unsigned added);
void load_bytes(u64 src, u64 dst, bool image);
void load_io(u64 read_bytes, u64 written);
void load_retire(VkCommandBuffer cb);
void load_report(FILE *out);
void load_upload(Dev *d, VkCommandBuffer cb, const VkCopyBufferToImageInfo2 *i,
                 VkFormat fmt, u32 bw, u32 bh, u32 bytes, u32 family);
void load_copy(Dev *d, VkCommandBuffer cb, const VkCopyImageInfo2 *i,
               VkFormat fmt, u32 bw, u32 bh, u32 bytes, u32 family);
u64 bc_payload(VkImage img);
