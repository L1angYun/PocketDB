/*
 * 文件名：main.c
 * 模块  ：程序入口（负责人：成员 B）
 * 功能  ：处理命令行参数，初始化控制台和存储层，然后进入命令循环。
 *
 * 用法：
 *   pocketdb                      进入交互模式
 *   pocketdb -d <数据目录>         指定数据存放目录（默认 data）
 *   pocketdb -f <脚本文件>         依次执行脚本中的命令后退出（用于测试）
 *   pocketdb -v                   显示版本号
 *   pocketdb -h                   显示帮助
 */
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#endif

#include "cli.h"
#include "common.h"
#include "storage.h"

/* 打印用法说明。
 * 不用 argv[0]：Windows 下它是系统代码页（GBK）编码，路径含中文时在 UTF-8 控制台会乱码 */
static void printUsage(void) {
    printf("用法：pocketdb [-d 数据目录] [-f 脚本文件] [-v] [-h]\n");
}

int main(int argc, char* argv[]) {
    const char* dataDir = "data";  /* 数据根目录 */
    const char* scriptFile = NULL; /* 脚本文件，NULL 表示交互模式 */
    FILE* fin;
    int i;

#ifdef _WIN32
    /* 源文件和输出都是 UTF-8，让 Windows 控制台按 UTF-8 显示和读取，避免中文乱码 */
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
#endif

    /* 解析命令行参数。需要值的选项要先检查后面确实还有参数（i + 1 < argc） */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            printUsage();
            return 0;
        } else if (strcmp(argv[i], "-v") == 0 || strcmp(argv[i], "--version") == 0) {
            printf("PocketDB %s\n", POCKETDB_VERSION);
            return 0;
        } else if (strcmp(argv[i], "-d") == 0 && i + 1 < argc) {
            dataDir = argv[++i];
        } else if (strcmp(argv[i], "-f") == 0 && i + 1 < argc) {
            scriptFile = argv[++i];
        } else {
            printf("无法识别的参数：%s\n", argv[i]);
            printUsage();
            return 1;
        }
    }

    /* 告诉存储层把数据放在哪里，必须在执行任何命令之前调用 */
    setDataRoot(dataDir);

    if (scriptFile == NULL) {
        /* 交互模式 */
        printf("PocketDB %s  输入命令，以分号结尾；输入 exit; 退出\n", POCKETDB_VERSION);
        runShell(stdin, true);
    } else {
        /* 脚本模式 */
        fin = fopen(scriptFile, "r");
        /* 文件不存在或没有权限时 fopen 返回 NULL，不检查就使用会崩溃 */
        if (fin == NULL) {
            printf("无法打开脚本文件：%s\n", scriptFile);
            return 1;
        }
        runShell(fin, false);
        fclose(fin);
    }
    return 0;
}
