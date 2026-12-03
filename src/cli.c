/*
 * 文件名：cli.c
 * 模块  ：命令行交互（负责人：成员 B）
 * 功能  ：实现 runShell。
 *
 * 处理规则：
 *   - 一条命令可以跨多行输入，直到出现分号才算结束；未结束时提示符变为 "     ...> "。
 *   - 一行里可以有多条命令，按分号依次执行。
 *   - 单引号内的分号不算命令结束（如 name='a;b'）。
 *   - 命令超过 MAX_SQL_LEN 时报错，并丢弃到下一个分号为止。
 *
 * 当前状态：骨架可用。TODO(B)：识别中文弯引号内的分号；输入结束时提示未完成的命令。
 */
#include "cli.h"

#include <ctype.h>
#include <string.h>

#include "common.h"
#include "executor.h"
#include "parser.h"

/* 判断字符串是否全是空白字符 */
static bool isBlank(const char* s) {
    for (; *s != '\0'; s++) {
        if (!isspace((unsigned char)*s)) {
            return false;
        }
    }
    return true;
}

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
    static char pending[MAX_SQL_LEN + 1];  /* 已读入、还没遇到分号的命令内容 */
    char line[1024];                       /* fgets 每次读入的一段 */
    size_t len = 0;                        /* pending 当前长度 */
    bool inQuote = false;                  /* 当前是否处在单引号字符串内部 */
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
            printf("%s", isBlank(pending) ? "PocketDB> " : "     ...> ");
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
            if (ch == '\'') {
                inQuote = !inQuote;
            }
            if (ch == ';' && !inQuote) {
                if (tooLong) {
                    printf("错误：命令过长（超过 %d 个字符），已忽略\n", MAX_SQL_LEN);
                } else if (!isBlank(pending)) {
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
            /* 换行在命令开头没有意义，跳过；在命令中间保留，避免跨行的单词粘在一起 */
            if (ch == '\n' && len == 0) {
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
}
