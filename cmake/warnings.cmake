# Every target built from this repository links `borba_warnings`: a warning breaks the build.
add_library(borba_warnings INTERFACE)

if(MSVC)
    target_compile_options(borba_warnings INTERFACE
        /W4
        /WX
        /permissive-
        /utf-8
        /Zc:__cplusplus
        /EHsc)
    # Qt headers are pulled in as external headers: their warnings are not ours to fix.
    target_compile_options(borba_warnings INTERFACE /external:anglebrackets /external:W0)
else()
    target_compile_options(borba_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
        -Wconversion
        -Wsign-conversion
        -Wshadow
        -Wswitch-enum
        -Wold-style-cast
        -Wnon-virtual-dtor
        -Woverloaded-virtual
        -Wnull-dereference
        -Wdouble-promotion
        -Wformat=2
        -Werror)
    # Bounds and precondition checks in the standard library, on in every build type.
    target_compile_definitions(borba_warnings INTERFACE _GLIBCXX_ASSERTIONS)
endif()

# Qt string literals must be explicit about their encoding.
target_compile_definitions(borba_warnings INTERFACE
    QT_NO_CAST_FROM_ASCII
    QT_NO_CAST_TO_ASCII
    QT_NO_KEYWORDS
    QT_NO_NARROWING_CONVERSIONS_IN_CONNECT)
