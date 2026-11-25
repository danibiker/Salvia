#define SLJIT_CONFIG_PPC_64 1
#define SLJIT_PPC_64_ILP32 1
#define SLJIT_SINGLE_THREADED 1
#define SLJIT_UTIL_STACK 0
#define SLJIT_XBOX_EXEC_ALLOC_HOOK 1
#define SLJIT_MAME_SELFTEST_HOST 1
#define SLJIT_DEBUG 1
#define SLJIT_ARGUMENT_CHECKS 1
#define SLJIT_VERBOSE 0
void h_assert_fail(const char *file, int line);
void h_exit(int code);
#define SLJIT_ASSERT(x) do { if (!(x)) h_assert_fail(__FILE__, __LINE__); } while (0)
#define SLJIT_UNREACHABLE() h_assert_fail(__FILE__, __LINE__)
#define SLJIT_HALT_PROCESS() h_exit(98)
#define ST_PTR(p) ((sljit_sw)(sljit_s32)(sljit_u32)(size_t)(p))
