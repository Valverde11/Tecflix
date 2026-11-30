// main() común de los ejecutables de prueba de streaming. Cada prueba tiene su propia
// función con nombre distinto para que LLVM pueda combinar su cobertura con el main
// real de la API.
#undef main
int TECFLIX_TEST_ENTRY();
int main() { return TECFLIX_TEST_ENTRY(); }
