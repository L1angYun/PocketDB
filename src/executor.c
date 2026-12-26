/*
 * 文件名: executor.c
 * 模块  : 执行层（负责人: 成员 C / 吴天宇）
 * 功能  : 接收 parser 生成的 Command，完成类型检查、条件过滤、
 *         排序、表格输出，并调用 storage 层完成记录读写。
 *
 * 设计要点:
 *   1. 表结构较大（约 800KB），统一放在静态存储区 g_table，避免栈溢出。
 *   2. where 求值按 SQL 语义：and 优先级高于 or，从左到右分段计算。
 *   3. 排序采用稳定插入排序，保证相等记录的相对顺序不乱。
 *   4. 表格打印按终端显示宽度对齐，中文字符按 2 列宽度计算。
 */

#include "executor.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "storage.h"

/* ==================== 全局静态缓冲区 ==================== */

/*
 * 读入的整张表放在静态存储区。
 * Table 包含最多 1000 条记录，局部变量放在栈上容易栈溢出。
 */
static Table g_table;

/* ==================== 基础辅助函数 ==================== */

/*
 * 在当前表中按字段名查找列下标。
 * 字段名比较不区分大小写（parser 已统一转小写，这里仍做兼容）。
 * 返回值: 找到返回列下标(>=0)，找不到返回 -1。
 */
static int findColumnIndex(const Table* table, const char* colName) {
    for (int i = 0; i < table->columnCount; i++) {
        if (equalsIgnoreCase(table->columns[i].name, colName)) {
            return i;
        }
    }
    return -1;
}

/*
 * 将字段类型枚举转换为可读字符串，用于 info table 输出。
 */
static const char* typeToString(ColumnType type) {
    switch (type) {
        case TYPE_INT:    return "int";
        case TYPE_FLOAT:  return "float";
        case TYPE_STRING: return "string";
        default:          return "unknown";
    }
}

/*
 * 计算字符串在终端中的显示宽度（列数）。
 * UTF-8 编码下：
 *   - ASCII (1 字节) 占 1 列；
 *   - 2 字节字符占 1 列；
 *   - 3 字节中文等字符占 2 列；
 *   - 4 字节字符占 2 列。
 * 用于解决含中文时表格对齐不齐的问题。
 */
static int displayWidth(const char* s) {
    int width = 0;
    const unsigned char* p = (const unsigned char*)s;

    while (*p != '\0') {
        if (*p < 0x80) {
            width += 1;
            p += 1;
        } else if ((*p & 0xE0) == 0xC0) {
            width += 1;
            p += 2;
        } else if ((*p & 0xF0) == 0xE0) {
            width += 2;
            p += 3;
        } else if ((*p & 0xF8) == 0xF0) {
            width += 2;
            p += 4;
        } else {
            /* 非法字节，按单字节宽处理，避免死循环 */
            width += 1;
            p += 1;
        }
    }
    return width;
}

/*
 * 按目标显示宽度打印字符串，右侧补空格。
 */
static void printPadded(const char* s, int targetWidth) {
    fputs(s, stdout);
    int w = displayWidth(s);
    for (int i = w; i < targetWidth; i++) {
        putchar(' ');
    }
}

/*
 * 把 Value 格式化为字符串，用于 select 表格输出。
 * 浮点数采用定点格式并去除末尾多余的 0，避免出现 1.23457e+06 这种科学计数法。
 */
static void formatValue(const Value* v, char* buf, size_t bufSize) {
    if (v == NULL || buf == NULL || bufSize == 0) {
        return;
    }

    if (v->type == TYPE_INT) {
        snprintf(buf, bufSize, "%d", v->intVal);
    } else if (v->type == TYPE_FLOAT) {
        /* 先用 %f 输出 6 位小数，再裁掉末尾 0 */
        snprintf(buf, bufSize, "%.6f", v->floatVal);
        char* dot = strchr(buf, '.');
        if (dot != NULL) {
            char* end = buf + strlen(buf) - 1;
            while (end > dot && *end == '0') {
                *end = '\0';
                end--;
            }
            if (end == dot) {
                *end = '\0';
            }
        }
    } else if (v->type == TYPE_STRING) {
        snprintf(buf, bufSize, "%s", v->strVal);
    } else {
        buf[0] = '\0';
    }
}
/* ==================== 字面量与条件转换 ==================== */

/*
 * 将 parser 给出的 Literal 按目标字段类型转换为 Value。
 * 检查规则：
 *   1. string 字段必须带单引号，且长度不能超过 MAX_STRING_LEN；
 *   2. int / float 字段不能带引号；
 *   3. 数字转换使用 strtol / strtod，并检查整个字符串都被消费，
 *      防止 "12abc" 被误转成 12；
 *   4. 转换失败时把原因写入 errBuf。
 * 返回 true 表示转换成功，false 表示失败。
 */
static bool parseLiteral(const Literal* lit, ColumnType targetType, Value* out,
                         char* errBuf, size_t errSize) {
    if (lit == NULL || out == NULL) {
        return false;
    }

    /* 字符串类型：必须带单引号 */
    if (targetType == TYPE_STRING) {
        if (!lit->quoted) {
            snprintf(errBuf, errSize, "字符串字段的值必须用单引号包围: %s", lit->text);
            return false;
        }
        if (!copyString(out->strVal, sizeof(out->strVal), lit->text)) {
            snprintf(errBuf, errSize, "字符串过长: %s", lit->text);
            return false;
        }
        out->type = TYPE_STRING;
        return true;
    }

    /* 数值类型：不允许带单引号 */
    if (lit->quoted) {
        snprintf(errBuf, errSize, "数值字段不能使用带引号的值: '%s'", lit->text);
        return false;
    }
    if (lit->text[0] == '\0') {
        snprintf(errBuf, errSize, "数值不能为空");
        return false;
    }

    errno = 0;
    char* end = NULL;

    if (targetType == TYPE_INT) {
        long v = strtol(lit->text, &end, 10);
        /* 必须完整转换，且不能溢出 int 范围 */
        if (end == lit->text || *end != '\0' || errno == ERANGE ||
            v < INT_MIN || v > INT_MAX) {
            snprintf(errBuf, errSize, "无效的整数值: %s", lit->text);
            return false;
        }
        out->type = TYPE_INT;
        out->intVal = (int)v;
        return true;
    }

    if (targetType == TYPE_FLOAT) {
        double v = strtod(lit->text, &end);
        /* 必须完整转换，且不能溢出 */
        if (end == lit->text || *end != '\0' || errno == ERANGE) {
            snprintf(errBuf, errSize, "无效的浮点数值: %s", lit->text);
            return false;
        }
        out->type = TYPE_FLOAT;
        out->floatVal = v;
        return true;
    }

    snprintf(errBuf, errSize, "未知字段类型");
    return false;
}

/*
 * 比较两个同类型 Value 的大小。
 * 返回值: 小于返回 -1，等于返回 0，大于返回 1。
 */
static int compareValues(const Value* a, const Value* b) {
    if (a->type != b->type) {
        return 0;
    }

    if (a->type == TYPE_INT) {
        if (a->intVal < b->intVal) return -1;
        if (a->intVal > b->intVal) return 1;
        return 0;
    }

    if (a->type == TYPE_FLOAT) {
        if (a->floatVal < b->floatVal) return -1;
        if (a->floatVal > b->floatVal) return 1;
        return 0;
    }

    if (a->type == TYPE_STRING) {
        int c = strcmp(a->strVal, b->strVal);
        if (c < 0) return -1;
        if (c > 0) return 1;
        return 0;
    }

    return 0;
}

/*
 * 根据比较结果和比较运算符判断条件是否成立。
 */
static bool checkCompareOp(int cmp, CompareOp op) {
    switch (op) {
        case OP_EQ: return cmp == 0;
        case OP_NE: return cmp != 0;
        case OP_LT: return cmp < 0;
        case OP_GT: return cmp > 0;
        case OP_LE: return cmp <= 0;
        case OP_GE: return cmp >= 0;
        default:    return false;
    }
}
/*
 * 预校验并转换 insert / update 的 set 赋值列表。
 * 检查字段是否存在、是否被重复赋值，并完成字面量类型转换。
 */
static Result prepareAssignments(const Table* table, const Command* cmd,
                                 int colIdx[], Value vals[]) {
    bool seen[MAX_COLUMNS] = {false};
    char errBuf[MAX_MSG_LEN];

    for (int i = 0; i < cmd->assignmentCount; i++) {
        const Assignment* asg = &cmd->assignments[i];

        /* 检查字段是否存在 */
        int idx = findColumnIndex(table, asg->column);
        if (idx < 0) {
            return makeError("字段 %s 不存在", asg->column);
        }

        /* 同一字段不能在一条语句中重复赋值 */
        if (seen[idx]) {
            return makeError("字段 %s 被重复赋值", asg->column);
        }
        seen[idx] = true;

        /* 按目标字段类型解析值 */
        if (!parseLiteral(&asg->value, table->columns[idx].type, &vals[i],
                          errBuf, sizeof(errBuf))) {
            return makeError("%s", errBuf);
        }

        colIdx[i] = idx;
    }

    return makeOk("");
}

/*
 * 预校验并转换 where 子句中的所有条件。
 * 检查条件字段是否存在，并校验字面量类型是否与字段匹配。
 */
static Result prepareWhere(const Table* table, const WhereClause* where,
                           int colIdx[], Value vals[]) {
    char errBuf[MAX_MSG_LEN];

    for (int i = 0; i < where->conditionCount; i++) {
        const Condition* cond = &where->conditions[i];

        int idx = findColumnIndex(table, cond->column);
        if (idx < 0) {
            return makeError("条件中字段 %s 不存在", cond->column);
        }
        colIdx[i] = idx;

        if (!parseLiteral(&cond->value, table->columns[idx].type, &vals[i],
                          errBuf, sizeof(errBuf))) {
            return makeError("%s", errBuf);
        }
    }

    return makeOk("");
}

/*
 * 计算一条记录是否满足 where 条件。
 *
 * 求值规则（与 SQL 一致，and 优先级高于 or）：
 *   从左到右扫描条件：
 *     - 遇到 AND：把当前段结果与下一项相与；
 *     - 遇到 OR ：把当前段结果并入总结果，并开始新的一段；
 *   最后把最后一段并入总结果。
 *
 * 例如: a=1 and b<2 or c>3
 *   等价于 (a=1 and b<2) or (c>3)。
 */
static bool evalWhere(const WhereClause* where, const int colIdx[],
                      const Value vals[], const Record* rec) {
    /* 没有 where 条件时，默认所有记录都匹配 */
    if (where->conditionCount == 0) {
        return true;
    }

    bool segment = false;
    bool total = false;

    for (int i = 0; i < where->conditionCount; i++) {
        const Value* left = &rec->values[colIdx[i]];
        const Value* right = &vals[i];

        int cmp = compareValues(left, right);
        bool cur = checkCompareOp(cmp, where->conditions[i].op);

        if (i == 0) {
            segment = cur;
        } else {
            if (where->logicOps[i - 1] == LOGIC_AND) {
                /* AND 优先：继续在当前段内合并 */
                segment = segment && cur;
            } else {
                /* OR：结束当前段，开始新的一段 */
                total = total || segment;
                segment = cur;
            }
        }
    }

    return total || segment;
}
/* ==================== 各命令执行函数 ==================== */

/*
 * info table 命令：
 * 读入表文件，打印表名、字段数、记录数以及每个字段的名称和类型。
 */
static Result execInfoTable(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) {
        return res;
    }

    printf("表名: %s\n", g_table.name);
    printf("字段数: %d\n", g_table.columnCount);
    printf("记录数: %d\n", g_table.recordCount);
    printf("字段列表:\n");

    for (int i = 0; i < g_table.columnCount; i++) {
        printf("  %s (%s)\n",
               g_table.columns[i].name,
               typeToString(g_table.columns[i].type));
    }

    return makeOk("");
}

/*
 * insert 命令：
 *   1. 读入表；
 *   2. 校验并转换 set 列表；
 *   3. 未赋值的字段按类型取默认值：int -> 0，float -> 0.0，string -> 空串；
 *   4. 调用 appendRecord 在表文件末尾追加一条记录。
 */
static Result execInsert(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) {
        return res;
    }

    int colIdx[MAX_COLUMNS];
    Value vals[MAX_COLUMNS];

    res = prepareAssignments(&g_table, cmd, colIdx, vals);
    if (!res.ok) {
        return res;
    }

    Record rec;
    memset(&rec, 0, sizeof(rec));

    /* 为所有字段初始化默认值 */
    for (int c = 0; c < g_table.columnCount; c++) {
        ColumnType t = g_table.columns[c].type;
        rec.values[c].type = t;

        if (t == TYPE_INT) {
            rec.values[c].intVal = 0;
        } else if (t == TYPE_FLOAT) {
            rec.values[c].floatVal = 0.0;
        } else {
            rec.values[c].strVal[0] = '\0';
        }
    }

    /* 写入用户显式赋值的字段 */
    for (int i = 0; i < cmd->assignmentCount; i++) {
        rec.values[colIdx[i]] = vals[i];
    }

    res = appendRecord(cmd->name, &rec);
    if (!res.ok) {
        return res;
    }

    return makeOk("已插入 1 条记录");
}

/*
 * delete 命令：
 *   1. 读入整张表；
 *   2. 校验 where 条件；
 *   3. 删除所有满足 where 的记录（原地前移覆盖）；
 *   4. 若有删除，调用 saveTable 写回文件。
 */
static Result execDelete(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) {
        return res;
    }

    int colIdx[MAX_CONDITIONS];
    Value vals[MAX_CONDITIONS];

    res = prepareWhere(&g_table, &cmd->where, colIdx, vals);
    if (!res.ok) {
        return res;
    }

    int newCount = 0;
    int deleted = 0;

    for (int i = 0; i < g_table.recordCount; i++) {
        if (evalWhere(&cmd->where, colIdx, vals, &g_table.records[i])) {
            /* 满足条件，删除计数加一，不保留该记录 */
            deleted++;
        } else {
            /* 保留记录，前移到 newCount 位置 */
            if (newCount != i) {
                g_table.records[newCount] = g_table.records[i];
            }
            newCount++;
        }
    }

    g_table.recordCount = newCount;

    /* 只有确实删除了记录才需要写回磁盘 */
    if (deleted > 0) {
        res = saveTable(&g_table);
        if (!res.ok) {
            return res;
        }
    }

    return makeOk("已删除 %d 条记录", deleted);
}
/*
 * update 命令：
 *   1. 读入整张表；
 *   2. 校验并转换 set 赋值与 where 条件；
 *   3. 修改所有满足 where 的记录对应字段；
 *   4. 若有修改，调用 saveTable 写回文件。
 */
static Result execUpdate(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) {
        return res;
    }

    int asgIdx[MAX_COLUMNS];
    Value asgVals[MAX_COLUMNS];

    res = prepareAssignments(&g_table, cmd, asgIdx, asgVals);
    if (!res.ok) {
        return res;
    }

    int condIdx[MAX_CONDITIONS];
    Value condVals[MAX_CONDITIONS];

    res = prepareWhere(&g_table, &cmd->where, condIdx, condVals);
    if (!res.ok) {
        return res;
    }

    int updated = 0;

    for (int i = 0; i < g_table.recordCount; i++) {
        if (evalWhere(&cmd->where, condIdx, condVals, &g_table.records[i])) {
            /* 对满足条件的记录，逐个字段应用 set 赋值 */
            for (int j = 0; j < cmd->assignmentCount; j++) {
                g_table.records[i].values[asgIdx[j]] = asgVals[j];
            }
            updated++;
        }
    }

    /* 只有确实修改了记录才写回文件 */
    if (updated > 0) {
        res = saveTable(&g_table);
        if (!res.ok) {
            return res;
        }
    }

    return makeOk("已修改 %d 条记录", updated);
}

/*
 * select 命令：
 *   1. 读入表，确定要输出的列（* 或指定列）；
 *   2. 校验 where 条件和 order by 字段；
 *   3. 过滤出满足条件的记录下标；
 *   4. 按 order by 做稳定插入排序；
 *   5. 按 UTF-8 显示宽度计算每列宽度；
 *   6. 以对齐的表格形式输出到屏幕。
 */
static Result execSelect(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) {
        return res;
    }

    /* ---------- 1. 确定要输出的列 ---------- */
    int outCount = 0;
    int outIdx[MAX_COLUMNS];
    char outNames[MAX_COLUMNS][MAX_NAME_LEN + 1];

    if (cmd->selectAll) {
        /* select *：输出全部字段 */
        outCount = g_table.columnCount;
        for (int i = 0; i < outCount; i++) {
            outIdx[i] = i;
            copyString(outNames[i], sizeof(outNames[i]), g_table.columns[i].name);
        }
    } else {
        /* select col1, col2：逐个查找字段下标 */
        outCount = cmd->selectCount;
        for (int i = 0; i < outCount; i++) {
            int idx = findColumnIndex(&g_table, cmd->selectColumns[i]);
            if (idx < 0) {
                return makeError("查询字段 %s 不存在", cmd->selectColumns[i]);
            }
            outIdx[i] = idx;
            copyString(outNames[i], sizeof(outNames[i]), g_table.columns[idx].name);
        }
    }

    /* ---------- 2. 校验 where 条件 ---------- */
    int condIdx[MAX_CONDITIONS];
    Value condVals[MAX_CONDITIONS];

    res = prepareWhere(&g_table, &cmd->where, condIdx, condVals);
    if (!res.ok) {
        return res;
    }

    /* ---------- 3. 校验 order by 字段 ---------- */
    int orderIdx = -1;
    if (cmd->hasOrderBy) {
        orderIdx = findColumnIndex(&g_table, cmd->orderColumn);
        if (orderIdx < 0) {
            return makeError("排序字段 %s 不存在", cmd->orderColumn);
        }
    }

    /* ---------- 4. 过滤出匹配记录的下标 ---------- */
    int matched[MAX_RECORDS];
    int matchCount = 0;

    for (int i = 0; i < g_table.recordCount; i++) {
        if (evalWhere(&cmd->where, condIdx, condVals, &g_table.records[i])) {
            matched[matchCount++] = i;
        }
    }

    /* ---------- 5. 稳定插入排序 ---------- */
    /*
     * 采用插入排序而不是 qsort，原因是：
     *   1. qsort 不稳定，相等记录的顺序可能被打乱；
     *   2. 记录数上限 1000，插入排序足够快；
     *   3. 可以直接根据 cmd->orderDesc 决定升降序。
     */
    if (cmd->hasOrderBy && matchCount > 1) {
        for (int i = 1; i < matchCount; i++) {
            int key = matched[i];
            const Value* keyVal = &g_table.records[key].values[orderIdx];
            int j = i - 1;

            while (j >= 0) {
                const Value* curVal = &g_table.records[matched[j]].values[orderIdx];
                int cmp = compareValues(curVal, keyVal);

                /* 降序时，前面比 key 小则后移；升序时，前面比 key 大则后移 */
                bool shouldMove = cmd->orderDesc ? (cmp < 0) : (cmp > 0);
                if (!shouldMove) {
                    break;
                }

                matched[j + 1] = matched[j];
                j--;
            }
            matched[j + 1] = key;
        }
    }
        /* ---------- 6. 计算每列最大显示宽度 ---------- */
    int widths[MAX_COLUMNS];

    for (int c = 0; c < outCount; c++) {
        widths[c] = displayWidth(outNames[c]);
    }

    for (int m = 0; m < matchCount; m++) {
        const Record* rec = &g_table.records[matched[m]];
        for (int c = 0; c < outCount; c++) {
            char buf[MAX_STRING_LEN + 64];
            formatValue(&rec->values[outIdx[c]], buf, sizeof(buf));
            int w = displayWidth(buf);
            if (w > widths[c]) {
                widths[c] = w;
            }
        }
    }

    /* ---------- 7. 打印表头 ---------- */
    for (int c = 0; c < outCount; c++) {
        printPadded(outNames[c], widths[c]);
        if (c + 1 < outCount) {
            printf("  ");
        }
    }
    printf("\n");

    /* ---------- 8. 打印数据行 ---------- */
    for (int m = 0; m < matchCount; m++) {
        const Record* rec = &g_table.records[matched[m]];
        for (int c = 0; c < outCount; c++) {
            char buf[MAX_STRING_LEN + 64];
            formatValue(&rec->values[outIdx[c]], buf, sizeof(buf));
            printPadded(buf, widths[c]);
            if (c + 1 < outCount) {
                printf("  ");
            }
        }
        printf("\n");
    }

    return makeOk("");
}

/* ==================== 总入口 ==================== */

/*
 * 执行一条已解析的命令。
 * 根据 cmd->type 分派：
 *   - 库/表管理类命令直接转发给 storage 层；
 *   - 数据读写类命令交给本文件内的 execXxx 函数处理；
 *   - CMD_INVALID 返回 parser 给出的语法错误原因。
 */
Result execute(const Command* cmd) {
    /* 参数检查：防止空指针 */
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
