/*
 * 文件名：storage.h
 * 模块  ：存储层（负责人：成员 A）
 * 功能  ：管理数据库目录和表文件，负责把表读入内存、把表写回文件。
 *         上层（executor）只通过这里声明的函数访问磁盘，不直接读写文件。
 *
 * 磁盘布局：
 *   <数据根目录>/                 默认为程序运行目录下的 data/
 *     <库名>/                     一个数据库 = 一个文件夹
 *       <表名>.tbl                一张表 = 一个二进制文件
 *
 * 表文件格式（.tbl，小端序，所有长度单位为字节）：
 *   [文件头，共 376 字节]
 *     偏移 0    char[4]   魔数 "PKDB"，用来识别是否为本系统的表文件
 *     偏移 4    int32     格式版本号，当前为 1
 *     偏移 8    int32     字段个数 columnCount（1~10）
 *     偏移 12   int32     记录条数 recordCount（0~1000）
 *     偏移 16   字段定义区，固定 10 个槽位，每个槽位 36 字节：
 *                 char[32] 字段名（'\0' 结尾，不足补 0）
 *                 int32    字段类型（ColumnType 的取值）
 *               未使用的槽位全部填 0
 *   [记录区，紧跟文件头]
 *     共 recordCount 条定长记录，每条记录按字段顺序存放：
 *       int    -> int32，4 字节
 *       float  -> double，8 字节
 *       string -> char[64]，'\0' 结尾，不足补 0
 *     记录长度 recordSize = 各字段长度之和
 *     第 i 条记录的偏移 = 376 + i * recordSize（i 从 0 开始）
 *
 * 设计理由：记录定长，可以直接按偏移定位第 i 条记录；
 *           插入只需在文件末尾追加一条记录并修改文件头中的 recordCount，不必重写整个文件。
 *           注意要逐个字段读写，不能把 Column / Record 结构体整体 fwrite，
 *           因为结构体里有编译器填充的空隙，大小和上面的格式不一致。
 */
#ifndef POCKETDB_STORAGE_H
#define POCKETDB_STORAGE_H

#include "common.h"

/* 文件格式相关常量 */
#define TABLE_MAGIC "PKDB"   /* 魔数，只写入前 4 个字符，不含 '\0' */
#define TABLE_VERSION 1
#define COLUMN_NAME_SIZE 32  /* 文件中字段名占的字节数 */
#define COLUMN_SLOT_SIZE 36  /* 一个字段定义槽位 = 32 字节名字 + 4 字节类型 */
#define STRING_FIELD_SIZE 64 /* 文件中 string 字段占的字节数 */
#define TABLE_HEADER_SIZE (16 + MAX_COLUMNS * COLUMN_SLOT_SIZE)  /* 文件头总长度 = 376 */

/* 设置数据根目录，默认为 "data"。程序启动时由 main 调用一次 */
void setDataRoot(const char* dir);

/* ---------- 数据库管理 ---------- */

/* 创建数据库（建立文件夹）。库已存在或名字非法时返回错误 */
Result createDatabase(const char* dbName);

/* 删除数据库（删除文件夹及其中所有表文件）。若删除的是当前库，当前库置空 */
Result dropDatabase(const char* dbName);

/* 选择数据库，之后的表操作都在这个库中进行 */
Result useDatabase(const char* dbName);

/* 返回当前选中的库名，未选择时返回空字符串 ""（不会返回 NULL） */
const char* currentDatabase(void);

/* ---------- 数据表管理（都作用于当前库） ---------- */

/* 创建空表：写入只有文件头、没有记录的 .tbl 文件。
 * 需检查：已选库、表不存在、表数 < 10、字段数 1~10、字段名不重复 */
Result createTable(const char* tableName, const Column columns[], int columnCount);

/* 删除表文件 */
Result dropTable(const char* tableName);

/* 判断当前库中是否存在该表 */
bool tableExists(const char* tableName);

/* ---------- 记录读写 ---------- */

/* 把整张表（字段定义 + 全部记录）读入 *out。out 必须指向 static 或 malloc 得到的 Table */
Result loadTable(const char* tableName, Table* out);

/* 用内存中的 *table 整体覆盖写回文件（用于 delete / update 之后） */
Result saveTable(const Table* table);

/* 在表文件末尾追加一条记录，并把文件头中的 recordCount 加 1（用于 insert）。
 * 需检查：表存在、记录数 < 1000 */
Result appendRecord(const char* tableName, const Record* record);

#endif /* POCKETDB_STORAGE_H */
