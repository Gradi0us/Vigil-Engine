// Bản chạy như chương trình: chỉ có main, còn lõi nằm trong libvigilengine.so cạnh nó. App dùng nó cho phép thử và cho tiến trình con của CreateProcess.
int vigil_run_main(int argc, char **argv);
int main(int argc, char **argv) { return vigil_run_main(argc, argv); }
