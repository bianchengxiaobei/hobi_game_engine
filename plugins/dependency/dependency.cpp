#if defined(_WIN32)
#define HBN_SANDBOX_DEPENDENCY_EXPORT __declspec(dllexport)
#else
#define HBN_SANDBOX_DEPENDENCY_EXPORT
#endif

extern "C" HBN_SANDBOX_DEPENDENCY_EXPORT int hbn_sandbox_dependency_value() { return 37; }
