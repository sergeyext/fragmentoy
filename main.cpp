#include <iostream>

int main()
{
#if defined(__SANITIZE_ADDRESS__)
    std::cout << "Instrumentation detected: ASan\n";
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
    std::cout << "Instrumentation detected: ASan\n";
#endif
#endif
#if defined(FRAGMENTOY_UBSAN_ENABLED)
    std::cout << "Instrumentation detected: UBSan\n";
#endif
    std::cout << "Hello, World!" << std::endl;
    return 0;
}
