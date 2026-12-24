/* 存储管理测试（成员 A）：独立于 parser/executor，直接验证接口和磁盘格式。
 * 编译：gcc -std=c11 -Wall -Wextra -Isrc tests/test_storage_management.c
 *       src/storage.c src/common.c -o build/test_storage_management.exe
 * 运行：build/test_storage_management.exe <全新测试目录>
 * 只在指定的新目录内创建、删除测试数据；目录已存在时拒绝运行。
 */
#include "storage.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

int main(int argc, char** argv) {
    Column cols[3] = {{"id", TYPE_INT}, {"score", TYPE_FLOAT}, {"name", TYPE_STRING}};  /* 三种字段的顺序与下方预期文件头一致 */
    Column bad[2] = {{"id", TYPE_INT}, {"ID", TYPE_STRING}};  /* 两个字段仅大小写不同 */
    Column many[MAX_COLUMNS];
    unsigned char header[TABLE_HEADER_SIZE], expected[TABLE_HEADER_SIZE] = {0};  /* 分别保存实际和预期字节 */
    struct _stat info;
    FILE* file;
    char path[512], name[32];
    int i;
    if (argc != 2 || _stat(argv[1], &info) == 0) {  /* 防止覆盖已有测试目录 */
        puts("Usage: test_storage_management <new-directory>");
        return 1;
    }
    /* 初始化及没有选库时的行为。 */
    setDataRoot(argv[1]);
    assert(!createTable("student", cols, 3).ok);  /* 未选库时所有表操作应失败 */
    assert(!tableExists("student"));
    assert(!dropTable("student").ok);
    assert(!dropDatabase(NULL).ok);
    assert(!dropDatabase("../escape").ok);  /* 拒绝跨目录的库名 */
    assert(!dropDatabase("missing").ok);
    assert(!createDatabase("CON").ok);  /* 设备名不能当作目录 */
    assert(createDatabase("school").ok);
    assert(createDatabase("other").ok);
    assert(useDatabase("school").ok);
    assert(dropDatabase("other").ok);  /* 删除未选中的库 */
    assert(strcmp(currentDatabase(), "school") == 0);  /* 原选择应保留 */
    /* 非法字段数量、重复名称、类型和非法表名都不能生成文件。 */
    assert(!createTable("student", NULL, 3).ok);
    assert(!createTable("student", cols, 0).ok);
    assert(!createTable("student", cols, 11).ok);  /* 必须在访问数组前拒绝超限 */
    assert(!createTable("student", bad, 2).ok);
    bad[0].type = (ColumnType)99;  /* 构造枚举范围外的类型 */
    assert(!createTable("student", bad, 1).ok);
    assert(!createTable("../escape", cols, 3).ok);
    assert(!createTable("NUL", cols, 3).ok);  /* 设备名加扩展名后仍不可用 */
    assert(createTable("student", cols, 3).ok);
    assert(tableExists("student"));
    assert(!createTable("student", cols, 3).ok);  /* 重复创建不得改写表头 */
    /* 直接检查全部 376 字节，而不是仅通过同一套读写函数验证。 */
    snprintf(path, sizeof(path), "%s/school/student.tbl", argv[1]);
    file = fopen(path, "rb"); assert(file != NULL);
    assert(fread(header, 1, sizeof(header), file) == sizeof(header));
    assert(fgetc(file) == EOF); fclose(file);  /* 空表文件头之后必须立即结束 */
    memcpy(expected, "PKDB", 4); expected[4] = 1; expected[8] = 3;  /* 其他字节应当全为零 */
    memcpy(expected + 16, "id", 2); expected[48] = 1;  /* 首个槽位从偏移 */
    memcpy(expected + 52, "score", 5); expected[84] = 2;  /* 每个槽位占 */
    memcpy(expected + 88, "name", 4); expected[120] = 3;  /* 第三个字段验证字符串类型码 */
    assert(memcmp(header, expected, sizeof(header)) == 0);
    /* 最多十个字段、十张表，删除后应释放一个表名额。 */
    for (i = 0; i < MAX_COLUMNS; i++) {
        snprintf(many[i].name, sizeof(many[i].name), "c%d", i);
        many[i].type = TYPE_INT;
    }
    for (i = 0; i < 9; i++) {  /* 已有一张 */
        snprintf(name, sizeof(name), "t%d", i);
        assert(createTable(name, many, MAX_COLUMNS).ok);
    }
    assert(!createTable("overflow", cols, 3).ok);  /* 第十一张表应失败 */
    assert(dropTable("t0").ok);
    assert(!tableExists("t0"));
    assert(!dropTable("t0").ok);  /* 重复删除应报错 */
    assert(createTable("replacement", cols, 3).ok);
    /* 有非表文件时预检拒绝删库，原来的表和选库状态必须保留。 */
    snprintf(path, sizeof(path), "%s/school/keep.txt", argv[1]);
    file = fopen(path, "wb"); assert(file != NULL); fclose(file);
    assert(!dropDatabase("school").ok);
    assert(tableExists("student"));  /* 检查预检是否保护了已有表 */
    assert(strcmp(currentDatabase(), "school") == 0);
    assert(remove(path) == 0);
    assert(dropDatabase("school").ok);
    assert(currentDatabase()[0] == '\0');  /* 成功删除当前库后再检查状态 */
    snprintf(path, sizeof(path), "%s/school", argv[1]);
    assert(_stat(path, &info) != 0);
    assert(!useDatabase("school").ok);
    assert(createDatabase("empty").ok);
    assert(dropDatabase("empty").ok);
    puts("PASS: database deletion, table management, exact header, limits and errors");
    return 0;
}
