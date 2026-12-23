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
 /*
 * 文件名: executor.c
 * 模块  : 执行层 (负责人: 成员 C)
 * 功能  : 实现 execute，按命令种类分派到各个执行函数。
 */

#include "executor.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "storage.h"

/* 读入的表放在这里 (static 变量在静态存储区，不占栈空间) */
static Table g_table;

/* ==================== 内部辅助函数 ==================== */

/* 忽略大小写查找字段下标，找不到返回 -1 */
static int findColumnIndex(const Table* table, const char* colName) {
    for (int i = 0; i < table->columnCount; i++) {
        if (equalsIgnoreCase(table->columns[i].name, colName)) {
            return i;
        }
    }
    return -1;
}

/* 字段类型转字符串 (用于 info table 输出) */
static const char* typeToString(ColumnType type) {
    switch (type) {
        case TYPE_INT:    return "int";
        case TYPE_FLOAT:  return "float";
        case TYPE_STRING: return "string";
        default:          return "unknown";
    }
}

/* 按目标字段类型解析字面量，失败时写 errBuf 返回 false */
static bool parseLiteral(const Literal* lit, ColumnType targetType, Value* out,
                         char* errBuf, size_t errSize) {
    if (!lit || !out) return false;

    if (targetType == TYPE_STRING) {
        /* string 字段的值必须带单引号 */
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

    /* 数值字段不能带引号 */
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
        if (end == lit->text || *end != '\0' || errno == ERANGE ||
            v < INT_MIN || v > INT_MAX) {
            snprintf(errBuf, errSize, "无效的整数值: %s", lit->text);
            return false;
        }
        out->type = TYPE_INT;
        out->intVal = (int)v;
        return true;
    } else if (targetType == TYPE_FLOAT) {
        double v = strtod(lit->text, &end);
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
/* 比较两个同类型 Value，返回 -1 / 0 / 1 */
static int compareValues(const Value* a, const Value* b) {
    if (a->type != b->type) return 0;

    if (a->type == TYPE_INT) {
        if (a->intVal < b->intVal) return -1;
        if (a->intVal > b->intVal) return 1;
        return 0;
    } else if (a->type == TYPE_FLOAT) {
        if (a->floatVal < b->floatVal) return -1;
        if (a->floatVal > b->floatVal) return 1;
        return 0;
    } else if (a->type == TYPE_STRING) {
        int c = strcmp(a->strVal, b->strVal);
        if (c < 0) return -1;
        if (c > 0) return 1;
        return 0;
    }
    return 0;
}

/* 根据比较结果和操作符判断条件是否成立 */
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

/* 预校验并转换 insert/update 的赋值列表 */
static Result prepareAssignments(const Table* table, const Command* cmd,
                                 int colIdx[], Value vals[]) {
    bool seen[MAX_COLUMNS] = {false};
    char errBuf[MAX_MSG_LEN];

    for (int i = 0; i < cmd->assignmentCount; i++) {
        const Assignment* asg = &cmd->assignments[i];
        int idx = findColumnIndex(table, asg->column);
        if (idx < 0) {
            return makeError("字段 %s 不存在", asg->column);
        }
        if (seen[idx]) {
            return makeError("字段 %s 被重复赋值", asg->column);
        }
        seen[idx] = true;

        if (!parseLiteral(&asg->value, table->columns[idx].type, &vals[i],
                          errBuf, sizeof(errBuf))) {
            return makeError("%s", errBuf);
        }
        colIdx[i] = idx;
    }
    return makeOk("");
}

/* 预校验并转换 where 条件 */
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
 * 计算 where 是否匹配一条记录
 * 规则：从左到右扫描，and 优先于 or。
 */
static bool evalWhere(const WhereClause* where, const int colIdx[],
                      const Value vals[], const Record* rec) {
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
                segment = segment && cur;
            } else { /* LOGIC_OR */
                total = total || segment;
                segment = cur;
            }
        }
    }
    return total || segment;
}

/* 把 Value 格式化成字符串用于表格输出 */
static void formatValue(const Value* v, char* buf, size_t bufSize) {
    if (v->type == TYPE_INT) {
        snprintf(buf, bufSize, "%d", v->intVal);
    } else if (v->type == TYPE_FLOAT) {
        snprintf(buf, bufSize, "%g", v->floatVal);
    } else if (v->type == TYPE_STRING) {
        snprintf(buf, bufSize, "%s", v->strVal);
    } else {
        buf[0] = '\0';
    }
}

/* ==================== 各命令执行函数 ==================== */

/* info table: 读表后打印字段名、字段类型、记录数 */
static Result execInfoTable(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) return res;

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

/* insert: 对照字段类型转 Value，没赋值的取默认值，然后 appendRecord */
static Result execInsert(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) return res;

    int colIdx[MAX_COLUMNS];
    Value vals[MAX_COLUMNS];
    res = prepareAssignments(&g_table, cmd, colIdx, vals);
    if (!res.ok) return res;

    Record rec;
    memset(&rec, 0, sizeof(rec));

    /* 初始化默认值：0 / 0.0 / 空串 */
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

    /* 写入显式赋值 */
    for (int i = 0; i < cmd->assignmentCount; i++) {
        rec.values[colIdx[i]] = vals[i];
    }

    res = appendRecord(cmd->name, &rec);
    if (!res.ok) return res;

    return makeOk("已插入 1 条记录");
}
/* delete: LoadTable -> 删除满足 where 的记录 -> saveTable */
static Result execDelete(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) return res;

    int colIdx[MAX_CONDITIONS];
    Value vals[MAX_CONDITIONS];
    res = prepareWhere(&g_table, &cmd->where, colIdx, vals);
    if (!res.ok) return res;

    int newCount = 0;
    int deleted = 0;

    for (int i = 0; i < g_table.recordCount; i++) {
        if (evalWhere(&cmd->where, colIdx, vals, &g_table.records[i])) {
            deleted++;
        } else {
            if (newCount != i) {
                g_table.records[newCount] = g_table.records[i];
            }
            newCount++;
        }
    }
    g_table.recordCount = newCount;

    if (deleted > 0) {
        res = saveTable(&g_table);
        if (!res.ok) return res;
    }
    return makeOk("已删除 %d 条记录", deleted);
}

/* update: LoadTable -> 修改满足 where 的记录 -> saveTable */
static Result execUpdate(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) return res;

    int asgIdx[MAX_COLUMNS];
    Value asgVals[MAX_COLUMNS];
    res = prepareAssignments(&g_table, cmd, asgIdx, asgVals);
    if (!res.ok) return res;

    int condIdx[MAX_CONDITIONS];
    Value condVals[MAX_CONDITIONS];
    res = prepareWhere(&g_table, &cmd->where, condIdx, condVals);
    if (!res.ok) return res;

    int updated = 0;
    for (int i = 0; i < g_table.recordCount; i++) {
        if (evalWhere(&cmd->where, condIdx, condVals, &g_table.records[i])) {
            for (int j = 0; j < cmd->assignmentCount; j++) {
                g_table.records[i].values[asgIdx[j]] = asgVals[j];
            }
            updated++;
        }
    }

    if (updated > 0) {
        res = saveTable(&g_table);
        if (!res.ok) return res;
    }
    return makeOk("已修改 %d 条记录", updated);
}

/* select: LoadTable -> 过滤 -> 排序 -> 只取需要的字段 -> 表格形式输出 */
static Result execSelect(const Command* cmd) {
    Result res = loadTable(cmd->name, &g_table);
    if (!res.ok) return res;

    /* 1. 确定要输出的列 */
    int outCount = 0;
    int outIdx[MAX_COLUMNS];
    char outNames[MAX_COLUMNS][MAX_NAME_LEN + 1];

    if (cmd->selectAll) {
        outCount = g_table.columnCount;
        for (int i = 0; i < outCount; i++) {
            outIdx[i] = i;
            copyString(outNames[i], sizeof(outNames[i]), g_table.columns[i].name);
        }
    } else {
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

    /* 2. 校验 where */
    int condIdx[MAX_CONDITIONS];
    Value condVals[MAX_CONDITIONS];
    res = prepareWhere(&g_table, &cmd->where, condIdx, condVals);
    if (!res.ok) return res;

    /* 3. 校验 order by */
    int orderIdx = -1;
    if (cmd->hasOrderBy) {
        orderIdx = findColumnIndex(&g_table, cmd->orderColumn);
        if (orderIdx < 0) {
            return makeError("排序字段 %s 不存在", cmd->orderColumn);
        }
    }

    /* 4. 过滤出匹配记录的下标 */
    int matched[MAX_RECORDS];
    int matchCount = 0;
    for (int i = 0; i < g_table.recordCount; i++) {
        if (evalWhere(&cmd->where, condIdx, condVals, &g_table.records[i])) {
            matched[matchCount++] = i;
        }
    }

    /* 5. 稳定插入排序 (1000 条以内足够快) */
    if (cmd->hasOrderBy && matchCount > 1) {
        for (int i = 1; i < matchCount; i++) {
            int key = matched[i];
            const Value* keyVal = &g_table.records[key].values[orderIdx];
            int j = i - 1;

            while (j >= 0) {
                const Value* curVal = &g_table.records[matched[j]].values[orderIdx];
                int cmp = compareValues(curVal, keyVal);
                bool shouldMove = cmd->orderDesc ? (cmp < 0) : (cmp > 0);
                if (!shouldMove) break;
                matched[j + 1] = matched[j];
                j--;
            }
            matched[j + 1] = key;
        }
    }

    /* 6. 计算各列最大宽度 */
    int widths[MAX_COLUMNS];
    for (int c = 0; c < outCount; c++) {
        widths[c] = (int)strlen(outNames[c]);
    }

    for (int m = 0; m < matchCount; m++) {
        const Record* rec = &g_table.records[matched[m]];
        for (int c = 0; c < outCount; c++) {
            char buf[MAX_STRING_LEN + 64];
            formatValue(&rec->values[outIdx[c]], buf, sizeof(buf));
            int len = (int)strlen(buf);
            if (len > widths[c]) widths[c] = len;
        }
    }

    /* 7. 打印表头 */
    for (int c = 0; c < outCount; c++) {
        printf("%-*s", widths[c], outNames[c]);
        if (c + 1 < outCount) printf("  ");
    }
    printf("\n");

    /* 8. 打印记录 */
    for (int m = 0; m < matchCount; m++) {
        const Record* rec = &g_table.records[matched[m]];
        for (int c = 0; c < outCount; c++) {
            char buf[MAX_STRING_LEN + 64];
            formatValue(&rec->values[outIdx[c]], buf, sizeof(buf));
            printf("%-*s", widths[c], buf);
            if (c + 1 < outCount) printf("  ");
        }
        printf("\n");
    }

    return makeOk("");
}

/* ==================== 总入口 ==================== */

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

        /* 语法错误: 把 parser 给出的原因原样返回 */
        case CMD_INVALID:
            return makeError("%s", cmd->errorMsg);

        /* exit 由 cli 处理，不应该走到这里 */
        default:
            return makeError("未知的命令类型");
    }
}
