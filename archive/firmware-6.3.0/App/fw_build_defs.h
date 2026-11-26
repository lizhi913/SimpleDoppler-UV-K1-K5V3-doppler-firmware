/* 构建期字符串宏。
 *
 * 这些值原本由 CMake 用 -DXXX=\"...\" 传进来，但在 Windows 上通过
 * subprocess 传含引号的 -D 参数会被 CRT 吃掉引号，反复踩坑。
 * 改成用 -include 强制包含这个头文件，值直接写死在这里。
 */
#ifndef F4HWN_BUILD_DEFS_H
#define F4HWN_BUILD_DEFS_H

#define AUTHOR_STRING           "F4HWN"
#define AUTHOR_STRING_1         "F4HWN"
#define AUTHOR_STRING_2         "F4HWN"

#define VERSION_STRING          "v6.3.0"
#define VERSION_STRING_1        "v6.3.0"
#define VERSION_STRING_2        "v6.3.0"
#define DISPLAY_VERSION_STRING_2 "v6.3.0"

#define BUILD_COMMIT            "sstv"
#define EDITION_STRING          "SSTV"

#endif
