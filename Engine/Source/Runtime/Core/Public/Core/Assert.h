#pragma once

class PAssert
{
public:
    static void Fail(const char* Expression, const char* File, int Line);
};

#define PE_DEBUG_BREAK() __debugbreak()

#if PE_BUILD_DEBUG

// The break lives in the macro so the debugger stops on the asserting line.
// C4127 is suppressed so that constant expressions such as PE_ASSERT(false) compile.
#define PE_ASSERT(Expression)                                 \
    do                                                        \
    {                                                         \
        __pragma(warning(suppress : 4127)) if (!(Expression)) \
        {                                                     \
            PAssert::Fail(#Expression, __FILE__, __LINE__);   \
            PE_DEBUG_BREAK();                                 \
        }                                                     \
    } while (false)

#define PE_VERIFY(Expression) PE_ASSERT(Expression)

#else

// sizeof keeps variables used only in the expression from being reported as unused, without evaluating it.
#define PE_ASSERT(Expression)        \
    do                               \
    {                                \
        (void)sizeof(!(Expression)); \
    } while (false)

#define PE_VERIFY(Expression) \
    do                        \
    {                         \
        (void)(Expression);   \
    } while (false)

#endif
