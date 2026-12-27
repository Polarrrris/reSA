/* Before the units of thirdparty/gtasamf's core: they use MSVC's __try, which libstdc++ defines as try for its own headers.
   So those come first, and then the word is the compiler's again (-fms-extensions) */
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#undef __try
