#pragma once
enum { UND_NO_MS = 2, UND_NO_RETURNS = 4, UND_NO_CONVENTION = 0x10, UND_NO_THIS = 0x60, UND_NO_ACCESS = 0x80, UND_NO_THROW = 0x100, UND_NO_MEMBER = 0x200, UND_NAME_ONLY = 0x1000, UND_NO_ARGS = 0x2000, UND_NO_ECSU = 0x8000 };
char *undecorate_name(const char *text, u32 flags); // malloc; NULL: không giải được
