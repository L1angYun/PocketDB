/*
 * 文件名：common.h
 * 模块  ：公共定义（三人共同维护，修改前需在组内确认）
 * 功能  ：定义全系统共用的常量、数据类型、模块之间传递的数据结构，
 *         以及几个通用的字符串小工具（实现在 common.c）。
 *
 * 模块关系：
 *   cli(命令行) --字符串--> parser(解析) --Command--> executor(执行) --Table--> storage(存储)
 *
 * 约定：
 *   1. 对外函数一般返回 Result，ok 为 false 时 message 中写明错误原因。
 *   2. 名字（库名、表名、字段名）统一按小写处理，由 parser 负责转换。
 *   3. 所有字符串都放在定长数组里，写入前必须检查长度，统一用 copyString 复制。
 */
#ifndef POCKETDB_COMMON_H
#define POCKETDB_COMMON_H

#include <stdbool.h>
#include <stddef.h>

/* ===================== 版本号（遵循 SemVer：主版本.次版本.修订号） ===================== */

/* 发布新版本时修改这里，并同步更新 CMakeLists.txt 和 CHANGELOG.md */
#define POCKETDB_VERSION "0.1.0"

/* ===================== 系统限制 ===================== */

#define MAX_TABLES 10       /* 一个数据库最多 10 张表（题目要求） */
#define MAX_COLUMNS 10      /* 一张表最多 10 个字段（题目要求） */
#define MAX_RECORDS 1000    /* 一张表最多 1000 条记录（题目要求） */
#define MAX_NAME_LEN 31     /* 库名 / 表名 / 字段名的最大字符数，数组长度为 MAX_NAME_LEN + 1 */
#define MAX_STRING_LEN 63   /* string 字段值的最大字符数，数组长度为 MAX_STRING_LEN + 1 */
#define MAX_CONDITIONS 10   /* 一个 where 子句最多 10 个条件 */
#define MAX_MSG_LEN 256     /* 提示信息、错误信息的最大长度（含 '\0'） */

/* ===================== 字段与记录 ===================== */

/* 字段类型。取值会写入表文件，所以不要改动已有数字 */
typedef enum {
    TYPE_INT = 1,     /* 整数，文件中占 4 字节 */
    TYPE_FLOAT = 2,   /* 浮点数，内存和文件中都用 double，占 8 字节 */
    TYPE_STRING = 3   /* 字符串，文件中占 64 字节 */
} ColumnType;

/* 一个字段的定义：字段名 + 字段类型 */
typedef struct {
    char name[MAX_NAME_LEN + 1];
    ColumnType type;
} Column;

/* 一个字段的值。只有与 type 对应的那个成员有意义 */
typedef struct {
    ColumnType type;
    int intVal;
    double floatVal;
    char strVal[MAX_STRING_LEN + 1];
} Value;

/* 一条记录：按表中字段的顺序依次存放每个字段的值 */
typedef struct {
    Value values[MAX_COLUMNS];
} Record;

/*
 * 一张表在内存中的完整样子：表名 + 字段定义 + 全部记录。
 * 注意：Table 约 800KB，不能定义成函数里的局部变量（会栈溢出），
 *       请定义成 static 变量或用 malloc 申请。
 */
typedef struct {
    char name[MAX_NAME_LEN + 1];
    int columnCount;
    Column columns[MAX_COLUMNS];
    int recordCount;
    Record records[MAX_RECORDS];
} Table;

/* ===================== 命令（parser 的输出，executor 的输入） ===================== */

/* 命令种类 */
typedef enum {
    CMD_CREATE_DATABASE,  /* create database xxx; */
    CMD_DROP_DATABASE,    /* drop database xxx; */
    CMD_USE,              /* use xxx; */
    CMD_CREATE_TABLE,     /* create table xxx (int a, string b, ...); */
    CMD_DROP_TABLE,       /* drop table xxx; */
    CMD_INFO_TABLE,       /* info table xxx; */
    CMD_INSERT,           /* insert into xxx set a=1, b='x'; */
    CMD_DELETE,           /* delete from xxx [where ...]; */
    CMD_UPDATE,           /* update xxx set a=1 [where ...];（题目要求“改”，语法由本组补充） */
    CMD_SELECT,           /* select a, b from xxx [where ...] [order by a [asc|desc]]; */
    CMD_EXIT,             /* exit; 或 quit; */
    CMD_INVALID           /* 语法错误，原因写在 Command.errorMsg */
} CommandType;

/*
 * 字面量：命令里写的一个值，保留原始文本。
 * parser 不知道表结构，所以只负责识别“是否带单引号”；
 * 转换成哪种类型、是否合法，由 executor 对照字段类型来判断。
 */
typedef struct {
    char text[MAX_STRING_LEN + 1];  /* 去掉引号后的文本，如 '210001' -> 210001，92.5 -> 92.5 */
    bool quoted;                    /* 原文是否用单引号包围 */
} Literal;

/* 赋值：用于 insert 和 update 的 set 部分，如 math=90 */
typedef struct {
    char column[MAX_NAME_LEN + 1];
    Literal value;
} Assignment;

/* 比较运算符 */
typedef enum {
    OP_EQ,  /* =  */
    OP_NE,  /* != 或 <> */
    OP_LT,  /* <  */
    OP_GT,  /* >  */
    OP_LE,  /* <= */
    OP_GE   /* >= */
} CompareOp;

/* 逻辑连接词 */
typedef enum {
    LOGIC_AND,
    LOGIC_OR
} LogicOp;

/* 单个条件，如 math<60 */
typedef struct {
    char column[MAX_NAME_LEN + 1];
    CompareOp op;
    Literal value;
} Condition;

/*
 * where 子句。conditionCount 为 0 表示没有 where。
 * 例：a=1 and b<2 or c>3
 *   conditions = [a=1, b<2, c>3]，conditionCount = 3
 *   logicOps   = [AND, OR]        （个数总是 conditionCount - 1）
 * 求值规则：and 优先于 or，与 SQL 一致。
 */
typedef struct {
    int conditionCount;
    Condition conditions[MAX_CONDITIONS];
    LogicOp logicOps[MAX_CONDITIONS - 1];
} WhereClause;

/* 一条解析后的命令。不同种类只使用其中一部分成员，其余保持为 0 */
typedef struct {
    CommandType type;
    char name[MAX_NAME_LEN + 1];          /* 库名或表名 */

    int columnCount;                      /* create table：字段个数 */
    Column columns[MAX_COLUMNS];          /* create table：字段定义 */

    int assignmentCount;                  /* insert / update：set 部分的个数 */
    Assignment assignments[MAX_COLUMNS];  /* insert / update：set 部分 */

    bool selectAll;                       /* select：是否为 select * */
    int selectCount;                      /* select：要显示的字段个数（selectAll 为 false 时有效） */
    char selectColumns[MAX_COLUMNS][MAX_NAME_LEN + 1];

    WhereClause where;                    /* delete / update / select：条件 */

    bool hasOrderBy;                      /* select：是否带 order by */
    char orderColumn[MAX_NAME_LEN + 1];   /* select：排序字段 */
    bool orderDesc;                       /* select：true 为降序，false 为升序（默认） */

    char errorMsg[MAX_MSG_LEN];           /* type 为 CMD_INVALID 时的错误原因 */
} Command;

/* ===================== 通用返回值 ===================== */

/* 函数执行结果：ok 表示是否成功，message 是给用户看的提示或错误原因 */
typedef struct {
    bool ok;
    char message[MAX_MSG_LEN];
} Result;

/* 构造成功结果。用法与 printf 相同，例：makeOk("已创建表 %s", name)；无提示时传 "" */
Result makeOk(const char* fmt, ...);

/* 构造失败结果。用法与 printf 相同，例：makeError("表 %s 不存在", name) */
Result makeError(const char* fmt, ...);

/* ===================== 字符串小工具 ===================== */

/*
 * 安全复制字符串：最多复制 dstSize - 1 个字符，保证结果以 '\0' 结尾。
 * 返回 true 表示完整复制；返回 false 表示 src 太长被截断（调用者应当报错）。
 */
bool copyString(char* dst, size_t dstSize, const char* src);

/* 把字符串中的英文字母原地转成小写 */
void toLowerInPlace(char* s);

/* 原地去掉字符串首尾的空白字符 */
void trimInPlace(char* s);

/* 不区分大小写比较两个字符串是否相等 */
bool equalsIgnoreCase(const char* a, const char* b);

#endif /* POCKETDB_COMMON_H */
