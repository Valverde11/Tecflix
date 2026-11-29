// The C runtime entry is shared by the test executables. Each instrumented
// test body has a distinct name so LLVM can combine it with the real API main.
#undef main
int TECFLIX_TEST_ENTRY();
int main() { return TECFLIX_TEST_ENTRY(); }
