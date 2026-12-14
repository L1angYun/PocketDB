/* 独立运行两次，验证跨进程持久化。参数为 write/read 和同一测试根目录。 */
#include "storage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static Table t;

int main(int argc, char** argv) {
    Column cols[] = {{"id", TYPE_INT}, {"score", TYPE_FLOAT}, {"name", TYPE_STRING}};
    static Record row;
    int i;
    assert(argc == 3);
    setDataRoot(argv[2]);
    row.values[0].type = TYPE_INT;
    row.values[0].intVal = -42;
    row.values[1].type = TYPE_FLOAT;
    row.values[1].floatVal = 92.5;
    row.values[2].type = TYPE_STRING;
    copyString(row.values[2].strVal, STRING_FIELD_SIZE, "中文");
    if (!strcmp(argv[1], "write")) {
        assert(createDatabase("demo").ok);
        assert(useDatabase("demo").ok);
        assert(createTable("student", cols, 3).ok);
        assert(loadTable("student", &t).ok && t.recordCount == 0);
        assert(appendRecord("student", &row).ok);
        return 0;
    }
    assert(!strcmp(argv[1], "read"));
    assert(useDatabase("demo").ok);
    assert(loadTable("student", &t).ok && t.recordCount == 1);
    assert(t.records[0].values[0].intVal == -42);
    assert(t.records[0].values[1].floatVal == 92.5);
    assert(!strcmp(t.records[0].values[2].strVal, "中文"));
    /* 最后一列类型错误时，追加和覆盖都应保留原记录。 */
    t.records[0].values[2].type = TYPE_INT;
    assert(!appendRecord("student", &t.records[0]).ok);
    assert(!saveTable(&t).ok);
    assert(loadTable("student", &t).ok && t.recordCount == 1);
    t.records[0].values[0].intVal = 88;
    assert(saveTable(&t).ok);
    assert(loadTable("student", &t).ok && t.records[0].values[0].intVal == 88);
    t.recordCount = 0;
    assert(saveTable(&t).ok);
    assert(loadTable("student", &t).ok && !t.recordCount);
    /* 验证第 1000 条可写，第 1001 条被拒绝。 */
    for (i = 0; i < MAX_RECORDS; i++) assert(appendRecord("student", &row).ok);
    assert(!appendRecord("student", &row).ok);
    assert(loadTable("student", &t).ok && t.recordCount == MAX_RECORDS);
    assert(t.records[MAX_RECORDS-1].values[1].floatVal == 92.5);
    /* 只破坏本次新建的测试表，确认长度与文件头不一致时拒绝读取。 */
    assert(createTable("broken", cols, 3).ok);
    char path[512];
    snprintf(path, sizeof(path), "%s/demo/broken.tbl", argv[2]);
    FILE* f = fopen(path, "ab");
    assert(f && fputc(1, f) != EOF && fclose(f) == 0);
    assert(!loadTable("broken", &t).ok);
    assert(!appendRecord("broken", &row).ok);
    puts("PASS: persistence, rollback, update, delete, capacity");
    return 0;
}
