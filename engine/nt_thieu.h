#pragma once
#include "nt.h"
#include "toi_uu.h"

void missing_symbol(const char *kind, const char *dll, const char *name, u16 ordinal, const Module *from);
void missing_event(Cpu *c, const char *kind, const char *name);
ApiFn missing_bind(const Api *api);
