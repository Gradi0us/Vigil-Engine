// Bản chạy như chương trình: cùng mã với thư viện, chỉ khác là có main. App dùng nó cho phép thử và cho tiến trình con của CreateProcess.
void bionic_begin(void); void relay_join(void);
int vigil_main(int argc, char **argv);
int main(int argc, char **argv) { bionic_begin(); relay_join(); return vigil_main(argc, argv); }
