/*
 * 文件名：common.c
 * 模块  ：公共定义（三人共同维护）
 * 功能  ：实现 common.h 中声明的 Result 构造函数和字符串小工具。
 */
#include "common.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

Result makeOk(const char* fmt, ...) {
    Result r;
    va_list args;

    r.ok = true;
    /* 参数检查：fmt 为空时给出空提示，避免 vsnprintf 访问空指针 */
    if (fmt == NULL) {
        r.message[0] = '\0';
        return r;
    }
    /* vsnprintf 会按 sizeof(r.message) 截断，不会越界 */
    va_start(args, fmt);
    vsnprintf(r.message, sizeof(r.message), fmt, args);
    va_end(args);
    return r;
}

Result makeError(const char* fmt, ...) {
    Result r;
    va_list args;

    r.ok = false;
    if (fmt == NULL) {
        copyString(r.message, sizeof(r.message), "未知错误");
        return r;
    }
    va_start(args, fmt);
    vsnprintf(r.message, sizeof(r.message), fmt, args);
    va_end(args);
    return r;
}

bool copyString(char* dst, size_t dstSize, const char* src) {
    size_t i = 0;

    /* 目标缓冲区无效时什么也不做 */
    if (dst == NULL || dstSize == 0) {
        return false;
    }
    /* 源为空指针时当作空串处理 */
    if (src == NULL) {
        dst[0] = '\0';
        return true;
    }
    /* 逐字符复制，最多复制 dstSize - 1 个，给 '\0' 留位置 */
    while (src[i] != '\0' && i < dstSize - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = '\0';
    /* 如果 src 还没到结尾，说明被截断了 */
    return src[i] == '\0';
}

void toLowerInPlace(char* s) {
    if (s == NULL) {
        return;
    }
    for (; *s != '\0'; s++) {
        /* 转成 unsigned char 再传给 tolower，避免中文等字节为负数时出错 */
        *s = (char)tolower((unsigned char)*s);
    }
}

void trimInPlace(char* s) {
    size_t len;
    size_t start = 0;

    if (s == NULL) {
        return;
    }
    /* 先去掉尾部空白：从后往前把空白改成 '\0' */
    len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) {
        s[--len] = '\0';
    }
    /* 再去掉头部空白：找到第一个非空白字符，把后面整体前移 */
    while (s[start] != '\0' && isspace((unsigned char)s[start])) {
        start++;
    }
    if (start > 0) {
        memmove(s, s + start, len - start + 1);  /* +1 把 '\0' 一起移过去 */
    }
}

bool equalsIgnoreCase(const char* a, const char* b) {
    if (a == NULL || b == NULL) {
        return false;
    }
    /* 逐字符比较小写形式，直到某个字符串结束 */
    while (*a != '\0' && *b != '\0') {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
            return false;
        }
        a++;
        b++;
    }
    /* 两个字符串必须同时结束才算相等 */
    return *a == '\0' && *b == '\0';
}
