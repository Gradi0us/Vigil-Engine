#include <windows.h>
#include <cstdio>
#include <string>
#include <vector>
#include <sstream>
int main() {
    std::vector<int> values{2,4,6,8};
    std::ostringstream out;
    for (int x: values) out << x << "-";
    bool passed=out.str()=="2-4-6-8-";
    std::printf("WOWQA C++ bits=%u result=%d\n", unsigned(sizeof(void*)*8), passed);
    for (const char *name: {"vcruntime140.dll","msvcp140.dll","ucrtbase.dll"}) {
        HMODULE h=GetModuleHandleA(name);
        std::printf("WOWQA %s loaded=%d\n",name,h!=NULL);
    }
    return passed ? 0 : 1;
}
