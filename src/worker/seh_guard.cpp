// Kept in its own file: a function with __try may not contain C++ objects that need unwinding.
#include <windows.h>

namespace dvexo::worker {

unsigned long seh_guard(void (*fn)(void*), void* ctx) {
    __try {
        fn(ctx);
    } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ||
                        GetExceptionCode() == EXCEPTION_STACK_OVERFLOW ||
                        GetExceptionCode() == EXCEPTION_ILLEGAL_INSTRUCTION ||
                        GetExceptionCode() == EXCEPTION_INT_DIVIDE_BY_ZERO ||
                        GetExceptionCode() == EXCEPTION_IN_PAGE_ERROR
                    ? EXCEPTION_EXECUTE_HANDLER
                    : EXCEPTION_CONTINUE_SEARCH) {
        return GetExceptionCode();
    }
    return 0;
}

} // namespace dvexo::worker
