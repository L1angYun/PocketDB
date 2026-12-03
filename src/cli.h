/*
 * 文件名：cli.h
 * 模块  ：命令行交互（负责人：成员 B）
 * 功能  ：循环读入用户输入，按分号切出一条条命令，依次交给 parser 和 executor。
 */
#ifndef POCKETDB_CLI_H
#define POCKETDB_CLI_H

#include <stdbool.h>
#include <stdio.h>

#define MAX_SQL_LEN 4096  /* 一条命令（不含分号）的最大长度 */

/*
 * 运行命令循环，直到输入结束或遇到 exit / quit。
 *   in          输入来源：stdin（交互模式）或打开的脚本文件
 *   interactive 为 true 时打印提示符 "PocketDB> "；读脚本时为 false，改为回显每条命令
 */
void runShell(FILE* in, bool interactive);

#endif /* POCKETDB_CLI_H */
