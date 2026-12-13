/*
 * 文件名：cli.c
 * 模块  ：命令行交互（负责人：成员 B）
 * 功能  ：实现 runShell。
 *
 * 处理规则：
 *   - 一条命令可以跨多行输入，直到出现分号才算结束；未结束时提示符变为 "     ...> "。
 *   - 一行里可以有多条命令，按分号依次执行。
 *   - 单引号内的分号不算命令结束（如 name='a;b'），中文弯引号 ‘ ’ 也一样。
 *   - 从 -- 到行尾是注释，直接忽略；单引号内的 -- 是普通文字（如 name='a--b'）。
 *   - 命令超过 MAX_SQL_LEN 时报错，并丢弃到下一个分号为止。
 *   - 输入结束时如果还有没写分号的命令，不执行，只给出提示。
 */
#include "cli.h"

#include <ctype.h>
#include <string.h>

#include "common.h"
#include "executor.h"
#include "parser.h"

/*
 * 执行一条完整的命令（不含分号）。
 * 返回 false 表示用户要求退出。
 */
static bool runOneCommand(const char* sql) {
    static Command cmd;  /* Command 有几 KB，用 static 避免每次占用栈空间 */
    Result r;

    parseCommand(sql, &cmd);
    if (cmd.type == CMD_EXIT) {
        return false;
    }
    r = execute(&cmd);
    if (!r.ok) {
        printf("错误：%s\n", r.message);
    } else if (r.message[0] != '\0') {
        printf("%s\n", r.message);
    }
    return true;
}

void runShell(FILE* in, bool interactive) {
    static char pending[MAX_SQL_LEN + 1];  /* 已读入、还没遇到分号的命令内容（开头的空白不存） */
    char line[1024];                       /* fgets 每次读入的一段 */
    size_t len = 0;                        /* pending 当前长度 */
    char tail[4] = "";                     /* 最近读到的 3 个字节，tail[2] 是当前字符 */
    bool inQuote = false;                  /* 当前是否处在单引号字符串内部 */
    bool inComment = false;                /* 当前是否处在 -- 注释内部 */
    bool tooLong = false;                  /* 当前命令是否已超长 */
    bool atLineStart = true;               /* 是否在新一行的开头（决定要不要打印提示符） */
    size_t i;

    if (in == NULL) {
        return;
    }
    pending[0] = '\0';

    while (true) {
        /* 交互模式下在行首打印提示符：新命令用主提示符，续行用次提示符 */
        if (interactive && atLineStart) {
            printf("%s", len == 0 ? "PocketDB> " : "     ...> ");
            fflush(stdout);
        }
        if (fgets(line, sizeof(line), in) == NULL) {
            break;  /* 输入结束（文件读完或 Ctrl+Z） */
        }
        /* 一行比 line 长时 fgets 只读入一部分，没读到 '\n' 就说明还在同一行 */
        atLineStart = strchr(line, '\n') != NULL;

        /* 逐字符扫描，遇到引号外的分号就切出一条命令 */
        for (i = 0; line[i] != '\0'; i++) {
            char ch = line[i];
            if (ch == '\r') {
                continue;  /* 忽略 Windows 换行中的 '\r' */
            }
            /* 注释一直到行尾。换行本身不算注释，继续往下处理 */
            if (inComment) {
                if (ch != '\n') {
                    continue;
                }
                inComment = false;
            }

            /* 记住最近 3 个字节。中文弯引号占 3 字节，可能正好被 fgets 分到两次读入，
             * 所以不能只在 line 里往后看，要用 tail 往前看 */
            tail[0] = tail[1];
            tail[1] = tail[2];
            tail[2] = ch;

            /* 当前字符是英文引号，或者刚好凑齐一个弯引号：进入或离开字符串 */
            if (quoteLength(&tail[2]) == 1 || quoteLength(tail) == 3) {
                inQuote = !inQuote;
            }

            /* 引号外连续两个减号：注释开始。第一个减号已经存进 pending 了，要退掉 */
            if (!inQuote && ch == '-' && tail[1] == '-') {
                if (len > 0 && pending[len - 1] == '-') {
                    pending[--len] = '\0';
                }
                inComment = true;
                continue;
            }

            if (ch == ';' && !inQuote) {
                if (tooLong) {
                    printf("错误：命令过长（超过 %d 个字符），已忽略\n", MAX_SQL_LEN);
                } else if (len > 0) {
                    if (!interactive) {
                        printf("PocketDB> %s;\n", pending);  /* 脚本模式回显命令 */
                    }
                    if (!runOneCommand(pending)) {
                        return;
                    }
                }
                /* 开始下一条命令 */
                len = 0;
                pending[0] = '\0';
                tooLong = false;
                continue;
            }
            /* 空白在命令开头没有意义，跳过；在命令中间保留，避免跨行的单词粘在一起 */
            if (len == 0 && isspace((unsigned char)ch)) {
                continue;
            }
            /* 追加字符前检查长度，防止越界 */
            if (len < MAX_SQL_LEN) {
                pending[len++] = ch;
                pending[len] = '\0';
            } else {
                tooLong = true;
            }
        }
    }

    /* 输入结束了，但最后一条命令还没等到分号：不执行，提醒用户 */
    if (len > 0) {
        trimInPlace(pending);
        printf("%s错误：最后一条命令没有以分号结尾%s，未执行：%s\n", interactive ? "\n" : "",
               inQuote ? "（单引号没有配对）" : "", pending);
    }
}
