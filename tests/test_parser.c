/*
 * 文件名：test_parser.c
 * 模块  ：解析层测试（负责人：成员 B）
 * 功能  ：不依赖存储层和执行层，单独检查 parseCommand 的解析结果。
 *         每条用例给出一条命令和预期结果，全部通过时程序返回 0。
 *
 * 编译运行：build.bat 会一起生成 build\test_parser.exe，直接运行即可。
 */
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>  /* 顺带验证：parser.h 与 windows.h 可以同时包含 */
#endif

#include "parser.h"

static int g_passed = 0;  /* 通过的检查项个数 */
static int g_failed = 0;  /* 失败的检查项个数 */
static Command g_cmd;     /* Command 有几 KB，用 static */

/*
 * 检查一个条件，失败时打印出来。
 * 用宏包一层是为了拿到条件的源码文字（#cond）和行号，方便定位。
 */
#define CHECK(cond) check((cond), #cond, __LINE__)

static void check(bool ok, const char* text, int line) {
    if (ok) {
        g_passed++;
    } else {
        g_failed++;
        printf("    [失败] 第 %d 行：%s\n", line, text);
    }
}

/* 解析一条命令并打印，返回是否解析成功（不是 CMD_INVALID） */
static bool parse(const char* sql) {
    parseCommand(sql, &g_cmd);
    if (g_cmd.type == CMD_INVALID) {
        printf("  %-60.60s -> 错误：%s\n", sql, g_cmd.errorMsg);
        return false;
    }
    printf("  %-60.60s -> 成功\n", sql);
    return true;
}

/* ---------------- 正确的命令：检查解析出的每个成员 ---------------- */

static void testDatabaseCommands(void) {
    printf("\n[库操作]\n");

    CHECK(parse("create database school"));
    CHECK(g_cmd.type == CMD_CREATE_DATABASE);
    CHECK(strcmp(g_cmd.name, "school") == 0);

    /* 关键字不区分大小写，名字统一转成小写 */
    CHECK(parse("CREATE DataBase School"));
    CHECK(g_cmd.type == CMD_CREATE_DATABASE);
    CHECK(strcmp(g_cmd.name, "school") == 0);

    CHECK(parse("drop database school"));
    CHECK(g_cmd.type == CMD_DROP_DATABASE);

    CHECK(parse("use school"));
    CHECK(g_cmd.type == CMD_USE);
    CHECK(strcmp(g_cmd.name, "school") == 0);

    CHECK(parse("exit"));
    CHECK(g_cmd.type == CMD_EXIT);
    CHECK(parse("QUIT"));
    CHECK(g_cmd.type == CMD_EXIT);
}

static void testTableCommands(void) {
    printf("\n[表操作]\n");

    CHECK(parse("create table user (string id, string name, float math, float cs, int age)"));
    CHECK(g_cmd.type == CMD_CREATE_TABLE);
    CHECK(strcmp(g_cmd.name, "user") == 0);
    CHECK(g_cmd.columnCount == 5);
    CHECK(strcmp(g_cmd.columns[0].name, "id") == 0);
    CHECK(g_cmd.columns[0].type == TYPE_STRING);
    CHECK(g_cmd.columns[2].type == TYPE_FLOAT);
    CHECK(strcmp(g_cmd.columns[4].name, "age") == 0);
    CHECK(g_cmd.columns[4].type == TYPE_INT);

    /* 括号、逗号两边有没有空格都可以 */
    CHECK(parse("create table t(int a,int b)"));
    CHECK(g_cmd.columnCount == 2);

    CHECK(parse("drop table user"));
    CHECK(g_cmd.type == CMD_DROP_TABLE);
    CHECK(strcmp(g_cmd.name, "user") == 0);

    CHECK(parse("info table user"));
    CHECK(g_cmd.type == CMD_INFO_TABLE);
}

static void testInsertUpdate(void) {
    printf("\n[插入与修改]\n");

    CHECK(parse("insert into user set id='210001', name='liming', math=90, cs=-92.5"));
    CHECK(g_cmd.type == CMD_INSERT);
    CHECK(strcmp(g_cmd.name, "user") == 0);
    CHECK(g_cmd.assignmentCount == 4);
    CHECK(strcmp(g_cmd.assignments[0].column, "id") == 0);
    CHECK(strcmp(g_cmd.assignments[0].value.text, "210001") == 0);
    CHECK(g_cmd.assignments[0].value.quoted);         /* 带引号 */
    CHECK(strcmp(g_cmd.assignments[3].value.text, "-92.5") == 0);
    CHECK(!g_cmd.assignments[3].value.quoted);        /* 数字不带引号 */

    /* 题目 PDF 里用的是中文弯引号 ‘ ’ */
    CHECK(parse("insert into user set id=\xE2\x80\x98" "210002\xE2\x80\x99"));
    CHECK(g_cmd.assignmentCount == 1);
    CHECK(strcmp(g_cmd.assignments[0].value.text, "210002") == 0);
    CHECK(g_cmd.assignments[0].value.quoted);

    CHECK(parse("update user set math=60, name='wang'"));
    CHECK(g_cmd.type == CMD_UPDATE);
    CHECK(g_cmd.assignmentCount == 2);
    CHECK(g_cmd.where.conditionCount == 0);  /* 没有 where 表示修改全部 */
}

/* ---------------- 错误的命令：应当报错，且提示里包含关键字 ---------------- */

typedef struct {
    const char* sql;      /* 输入 */
    const char* keyword;  /* 错误提示中应当出现的文字 */
} ErrorCase;

static void testErrors(void) {
    static const ErrorCase cases[] = {
        /* 命令开头 */
        {"hello world", "无法识别的命令"},           /* 不认识的命令 */
        {"create user", "database 或 table"},        /* create 后面少了 database/table */
        {"create database", "命令已经结束"},         /* 少了库名 */
        {"create database a b", "多余的内容"},       /* 名字后面多了东西 */
        {"use", "库名"},                             /* 少了库名 */
        {"use 123", "库名"},                         /* 数字不能当名字 */
        {"use aaaaaaaaaabbbbbbbbbbccccccccccdd", "过长"},  /* 32 个字符，超过上限 31 */
        {"exit now", "多余的内容"},                  /* exit 后面不能带东西 */
        {"drop user", "database 或 table"},          /* drop 后面少了 database/table */
        {"info user", "关键字 table"},               /* info 后面少了 table */
        /* create table */
        {"create table t ()", "字段类型"},           /* 至少要有一个字段 */
        {"create table t (double a)", "字段类型"},   /* 不支持的类型 */
        {"create table t (int a, int a)", "重复"},   /* 字段名重复 */
        {"create table t (int a, int b", "符号 )"},  /* 少了右括号 */
        {"create table t int a", "符号 ("},          /* 少了左括号 */
        {"create table t (int a1, int a2, int a3, int a4, int a5, int a6, "
         "int a7, int a8, int a9, int a10, int a11)", "最多"},  /* 11 个字段，超过上限 10 */
        /* insert / update */
        {"insert user set a=1", "关键字 into"},      /* 少了 into */
        {"insert into t a=1", "关键字 set"},         /* 少了 set */
        {"insert into t set a=", "一个值"},          /* 等号后面没有值 */
        {"insert into t set a=abc", "一个值"},  /* 字符串必须加引号 */
        {"insert into t set a=1 b=2", "多余的内容"},  /* 漏了逗号 */
        {"insert into t set a=1, a=2", "重复赋值"},
        {"update t a=1", "关键字 set"},
        {"select 名字 from t", "中文请写在单引号内"},  /* 词法错误也会传过来 */
    };
    int i;
    int n = (int)(sizeof(cases) / sizeof(cases[0]));

    printf("\n[错误命令]\n");
    for (i = 0; i < n; i++) {
        bool ok = parse(cases[i].sql);
        CHECK(!ok);
        CHECK(strstr(g_cmd.errorMsg, cases[i].keyword) != NULL);
    }
}

int main(void) {
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);  /* 源文件是 UTF-8，控制台也切到 UTF-8 才不会乱码 */
#endif
    testDatabaseCommands();
    testTableCommands();
    testInsertUpdate();
    testErrors();

    printf("\n通过 %d 项，失败 %d 项\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
