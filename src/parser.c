/*
 * 文件名：parser.c
 * 模块  ：解析层（负责人：成员 B）
 * 功能  ：实现词法分析 tokenize 和语法分析 parseCommand。
 *
 * 实现提示：
 *   - tokenize：逐字符扫描。字母/下划线开头读成 WORD；数字或“负号+数字”读成 NUMBER；
 *     遇到 ' 或中文弯引号读到下一个引号为止，得到 STRING；其余按符号处理，
 *     注意 <=、>=、!=、<> 是两个字符的符号。写入 text 前检查长度。
 *   - parseCommand：用一个下标在 token 数组上前进，按第一个关键字分派到
 *     parseCreate / parseInsert / parseSelect ... 等小函数，每个函数只管一种命令。
 *   - 关键字和名字统一转成小写（toLowerInPlace）；字符串值保持原样。
 *   - 中文弯引号在 UTF-8 下是 3 个字节：‘ = E2 80 98，’ = E2 80 99。
 *
 * 当前状态：骨架。只识别 exit / quit，其余命令待成员 B 完成。
 */
#include "parser.h"

#include <string.h>

int tokenize(const char* sql, Token tokens[], int maxTokens, char err[MAX_MSG_LEN]) {
    (void)sql;
    (void)tokens;
    (void)maxTokens;
    /* TODO(B)：实现词法分析，最后追加一个 TOK_END */
    copyString(err, MAX_MSG_LEN, "[解析层] tokenize 尚未实现");
    return -1;
}

void parseCommand(const char* sql, Command* cmd) {
    char text[16];

    /* 参数检查 */
    if (cmd == NULL) {
        return;
    }
    memset(cmd, 0, sizeof(*cmd));  /* 所有成员清零，未用到的部分保持为 0 */
    if (sql == NULL) {
        cmd->type = CMD_INVALID;
        copyString(cmd->errorMsg, sizeof(cmd->errorMsg), "命令为空");
        return;
    }

    /* 退出命令在骨架阶段就能用，方便测试。
     * copyString 返回 false 说明命令比 text 长，肯定不是 exit / quit */
    if (copyString(text, sizeof(text), sql)) {
        trimInPlace(text);
        if (equalsIgnoreCase(text, "exit") || equalsIgnoreCase(text, "quit")) {
            cmd->type = CMD_EXIT;
            return;
        }
    }

    /* TODO(B)：调用 tokenize，再按第一个关键字分派到各条命令的解析函数 */
    cmd->type = CMD_INVALID;
    copyString(cmd->errorMsg, sizeof(cmd->errorMsg), "[解析层] parseCommand 尚未实现");
}
