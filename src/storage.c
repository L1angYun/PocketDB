/*
 * 文件名：storage.c
 * 模块  ：存储层（负责人：成员 A）
 * 功能  ：实现 storage.h 中声明的数据库目录管理和表文件读写。
 *
 * 实现提示：
 *   - 目录操作：<direct.h> 的 _mkdir / _rmdir；遍历目录用 <io.h> 的
 *     _findfirst / _findnext / _findclose；删除文件用 remove；
 *     判断文件或目录是否存在用 <io.h> 的 _access(path, 0) == 0。
 *   - 二进制读写：fopen(path, "rb" / "wb" / "r+b") + fread / fwrite / fseek / fclose，
 *     每次 fopen 之后都要判断返回值是否为 NULL。
 *   - 路径拼接用 snprintf(path, sizeof(path), "%s/%s/%s.tbl", root, db, table)，
 *     并检查返回值是否 >= sizeof(path)（说明路径过长）。
 *   - 每个对外函数开头先检查参数（指针是否为 NULL、名字是否为空、是否过长、
 *     是否只含字母数字下划线、是否已选库等）。
 *
 * 当前状态：骨架。函数体都是占位实现，待成员 A 完成。
 */
#include "storage.h"

#include <stdio.h>

/* 数据根目录，默认 data */
static char g_dataRoot[256] = "data";

/* 当前选中的数据库名，空字符串表示还没有 use 任何库 */
static char g_currentDb[MAX_NAME_LEN + 1] = "";

/* 占位实现统一使用的提示，完成后删除 */
static Result notImplemented(const char* funcName) {
    return makeError("[存储层] %s 尚未实现", funcName);
}

void setDataRoot(const char* dir) {
    /* 空指针或空字符串没有意义，保持默认值 */
    if (dir == NULL || dir[0] == '\0') {
        return;
    }
    if (!copyString(g_dataRoot, sizeof(g_dataRoot), dir)) {
        /* 路径太长被截断时退回默认值，避免使用错误的目录 */
        copyString(g_dataRoot, sizeof(g_dataRoot), "data");
    }
    /* TODO(A)：根目录不存在时自动创建 */
}

Result createDatabase(const char* dbName) {
    (void)dbName;  /* 占位：避免“未使用参数”警告，实现后删除 */
    /* TODO(A)：检查名字合法 -> 检查是否已存在 -> _mkdir(g_dataRoot/dbName) */
    return notImplemented("createDatabase");
}

Result dropDatabase(const char* dbName) {
    (void)dbName;
    /* TODO(A)：检查存在 -> 删除文件夹内所有 .tbl -> _rmdir -> 若是当前库则清空 g_currentDb */
    return notImplemented("dropDatabase");
}

Result useDatabase(const char* dbName) {
    (void)dbName;
    /* TODO(A)：检查文件夹存在 -> 复制到 g_currentDb */
    return notImplemented("useDatabase");
}

const char* currentDatabase(void) {
    return g_currentDb;
}

Result createTable(const char* tableName, const Column columns[], int columnCount) {
    (void)tableName;
    (void)columns;
    (void)columnCount;
    /* TODO(A)：按 storage.h 中的格式写出只有文件头的 .tbl 文件 */
    return notImplemented("createTable");
}

Result dropTable(const char* tableName) {
    (void)tableName;
    /* TODO(A)：remove(g_dataRoot/g_currentDb/tableName.tbl) */
    return notImplemented("dropTable");
}

bool tableExists(const char* tableName) {
    (void)tableName;
    /* TODO(A)：判断表文件是否存在 */
    return false;
}

Result loadTable(const char* tableName, Table* out) {
    (void)tableName;
    (void)out;
    /* TODO(A)：读文件头（校验魔数和版本）-> 读字段定义 -> 逐条逐字段读记录 */
    return notImplemented("loadTable");
}

Result saveTable(const Table* table) {
    (void)table;
    /* TODO(A)：以 "wb" 打开，重写文件头和全部记录 */
    return notImplemented("saveTable");
}

Result appendRecord(const char* tableName, const Record* record) {
    (void)tableName;
    (void)record;
    /* TODO(A)：以 "r+b" 打开 -> 读 recordCount -> fseek 到末尾写记录 -> 回写 recordCount+1 */
    return notImplemented("appendRecord");
}
