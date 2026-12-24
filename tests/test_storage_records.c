/* 独立运行两次，验证跨进程持久化。参数为 write/read 和同一测试根目录。 */
#include "storage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static Table t;  /* 大表放在静态区以免栈溢出 */

int main(int argc, char** argv) {
    Column cols[] = {{"con", TYPE_INT}, {"score", TYPE_FLOAT}, {"name", TYPE_STRING}};  /* 字段不映射到文件名，允许 con */
    static Record row;  /* 零初始化未使用的列 */
    int i;
    assert(argc == 3);
    setDataRoot(argv[2]);
    row.values[0].type = TYPE_INT;
    row.values[0].intVal = -42;  /* 负数验证符号位 */
    row.values[1].type = TYPE_FLOAT;
    row.values[1].floatVal = 92.5;  /* 使用可精确表示的小数 */
    row.values[2].type = TYPE_STRING;
    copyString(row.values[2].strVal, STRING_FIELD_SIZE, "中文");  /* 验证多字节字符的保存 */
    if (!strcmp(argv[1], "write")) {
        assert(createDatabase("demo").ok);
        assert(useDatabase("demo").ok);
        assert(createTable("student", cols, 3).ok);
        assert(loadTable("student", &t).ok && t.recordCount == 0);  /* 新建表应当为空 */
        assert(appendRecord("student", &row).ok);
        return 0;  /* 结束进程使内存状态丢失 */
    }
    assert(!strcmp(argv[1], "read"));
    assert(useDatabase("demo").ok);  /* 新进程需要重新选库 */
    assert(loadTable("student", &t).ok && t.recordCount == 1);
    assert(t.records[0].values[0].intVal == -42);  /* 检查有符号整数 */
    assert(t.records[0].values[1].floatVal == 92.5);  /* 保留浮点值 */
    assert(!strcmp(t.records[0].values[2].strVal, "中文"));  /* 比较原始字符串内容 */
    /* 最后一列类型错误时，追加和覆盖都应保留原记录。 */
    t.records[0].values[2].type = TYPE_INT;  /* 前两列正常，最后一列触发失败 */
    assert(!appendRecord("student", &t.records[0]).ok);
    assert(!saveTable(&t).ok);
    assert(loadTable("student", &t).ok && t.recordCount == 1);  /* 回滚后文件长度和条数仍应匹配 */
    t.records[0].values[0].intVal = 88;
    assert(saveTable(&t).ok);
    assert(loadTable("student", &t).ok && t.records[0].values[0].intVal == 88);  /* 验证更新已实际写入磁盘 */
    t.recordCount = 0;  /* 将所有记录删除 */
    assert(saveTable(&t).ok);
    assert(loadTable("student", &t).ok && !t.recordCount);  /* 表仍存在但记录区已清空 */
    /* 验证第 1000 条可写，第 1001 条被拒绝。 */
    for (i = 0; i < MAX_RECORDS; i++) assert(appendRecord("student", &row).ok);
    assert(!appendRecord("student", &row).ok);  /* 超限操作不应改变原表 */
    assert(loadTable("student", &t).ok && t.recordCount == MAX_RECORDS);
    assert(t.records[MAX_RECORDS-1].values[1].floatVal == 92.5);  /* 抽查最后一个可用位置 */
    /* 只破坏本次新建的测试表，确认长度与文件头不一致时拒绝读取。 */
    assert(createTable("broken", cols, 3).ok);
    char path[512];
    snprintf(path, sizeof(path), "%s/demo/broken.tbl", argv[2]);
    FILE* f = fopen(path, "ab");
    assert(f && fputc(1, f) != EOF && fclose(f) == 0);  /* 额外字节破坏表头声明的长度 */
    assert(!loadTable("broken", &t).ok);
    assert(!appendRecord("broken", &row).ok);
    puts("PASS: persistence, rollback, update, delete, capacity");
    return 0;
}
