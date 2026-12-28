// Số liệu ngôn ngữ và bảng mã của Windows. Bảng do tools/bang_nls.py sinh ra
#ifndef NT_NLS_H
#define NT_NLS_H
#include "nt.h"
typedef struct { u32 lcid; bool neutral; const char *name, *own; } NlsLoc;     // neutral: chỉ có tiếng, không có nước ("ja")
typedef struct { u16 cp, hi[128]; } NlsSb;                                      // bảng mã một byte
typedef struct { u16 cp; u8 lo, last, lead[6]; const u16 *one, *two; } NlsDb;   // bảng mã một hoặc hai byte
extern const NlsLoc nls_locs[]; extern const int nls_nlocs;
extern const u32 nls_font[][8];
extern const NlsSb nls_sb[]; extern const int nls_nsb;
extern const NlsDb nls_db[]; extern const int nls_ndb;
const NlsLoc *nls_name(const char *name), *nls_lcid(u32 lcid);                  // NULL: không có. Tên rỗng hay NULL không được coi là ngôn ngữ mặc định ở đây
const NlsLoc *nls_words(const char *lang, const char *country);                 // theo tên tiếng Anh hoặc chữ viết tắt: "Japanese", "jpn", "Japan"
bool nls_text(const NlsLoc *l, u32 id, char *out, size_t cap);                  // false: giống en-US
bool nls_page(u32 cp);                                                          // có bảng cho cp này không
bool nls_two(u32 cp);                                                           // bảng mã hai byte
bool nls_lead(u32 cp, u8 b);                                                    // byte đầu của chữ hai byte
size_t nls_dec(u32 cp, const u8 *s, size_t n, u16 *o, size_t cap, bool *bad);   // trả số ô UTF-16 cần
size_t nls_enc(u32 cp, const u16 *s, size_t n, u8 *o, size_t cap, u8 def, bool *bad); // trả số byte cần
#endif
