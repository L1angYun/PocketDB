/*
 * 文件名：executor.c
 * 模块  ：执行层（负责人：成员 C）
 * 功能  ：实现 execute，按命令种类分派到各个执行函数。
 *
 * 实现提示：
 *   - 表很大（约 800KB），用下面的 static 变量 g_table 存放读入的表，不要定义局部 Table。
 *   - where 求值：先把每个条件算成 true/false，再按“and 优先于 or”合并。
 *     做法：从左到右扫描，遇到 and 就把当前结果与下一项相与；遇到 or 就把当前这一段
 *     的结果存起来、开始新的一段；最后把所有段相或。
 *   - 排序：qsort 的比较函数拿不到“按哪个字段、升序还是降序”，可以用 static 变量传进去；
 *     qsort 不稳定，相等的记录顺序可能被打乱，想要稳定可以自己写插入排序（1000 条足够快）。
 *   - 输出：先算出每一列的最大宽度，再用 printf("%-*s") 对齐打印。
 *
 * 当前状态：骨架。分派框架已写好，各执行函数待成员 C 完成。
 */
#include "executor.h"

#include <stddef.h>

#include "storage.h"

/* 读入的表放在这里（static 变量在静态存储区，不占栈空间） */
static Table g_table;

/* 占位实现统一使用的提示，完成后删除 */
static Result notImplemented(const char* what) {
    return makeError("[执行层] %s 尚未实现", what);
}

/* ---------- 各命令的执行函数（TODO(C)：逐个实现） ---------- */

static Result execInfoTable(const Command* cmd) {
    (void)cmd;
    (void)g_table;
    return notImplemented("info table");
}

static Result execInsert(const Command* cmd) {
    (void)cmd;
    return notImplemented("insert");
}

static Result execDelete(const Command* cmd) {
    (void)cmd;
    return notImplemented("delete");
}

static Result execUpdate(const Command* cmd) {
    (void)cmd;
    return notImplemented("update");
}

static Result execSelect(const Command* cmd) {
    (void)cmd;
    return notImplemented("select");
}

/* ---------- 总入口 ---------- */

Result execute(const Command* cmd) {
    /* 参数检查 */
    if (cmd == NULL) {
        return makeError("命令为空");
    }

    switch (cmd->type) {
        /* 库和表的管理直接交给存储层 */
        case CMD_CREATE_DATABASE:
            return createDatabase(cmd->name);
        case CMD_DROP_DATABASE:
            return dropDatabase(cmd->name);
        case CMD_USE:
            return useDatabase(cmd->name);
        case CMD_CREATE_TABLE:
            return createTable(cmd->name, cmd->columns, cmd->columnCount);
        case CMD_DROP_TABLE:
            return dropTable(cmd->name);

        /* 需要执行层处理数据的命令 */
        case CMD_INFO_TABLE:
            return execInfoTable(cmd);
        case CMD_INSERT:
            return execInsert(cmd);
        case CMD_DELETE:
            return execDelete(cmd);
        case CMD_UPDATE:
            return execUpdate(cmd);
        case CMD_SELECT:
            return execSelect(cmd);

        /* 语法错误：把 parser 给出的原因原样返回 */
        case CMD_INVALID:
            return makeError("%s", cmd->errorMsg);

        /* exit 由 cli 处理，不应该走到这里 */
        default:
            return makeError("未知的命令类型");
    }
}
