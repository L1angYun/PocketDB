/*
 * 文件名：parser.h
 * 模块  ：解析层（负责人：成员 B）
 * 功能  ：把一条完整的命令字符串（已去掉末尾分号）解析成 Command 结构体。
 *         parser 只检查语法，不访问磁盘、不知道表结构；
 *         “表是否存在”“值的类型对不对”等检查交给 executor。
 *
 * 支持的语法（大小写不敏感，[] 表示可选）：
 *   create database <名字>
 *   drop database <名字>
 *   use <名字>
 *   create table <名字> (<类型> <字段名>, ...)      类型为 int / float / string
 *   drop table <名字>
 *   info table <名字>
 *   insert into <表> set <字段>=<值>, ...
 *   delete from <表> [where <条件>]
 *   update <表> set <字段>=<值>, ... [where <条件>]
 *   select * | <字段>, ... from <表> [where <条件>] [order by <字段> [asc|desc]]
 *   exit / quit
 *
 *   <条件> := <单个条件> { and|or <单个条件> }
 *   <单个条件> := <字段> <运算符> <值>         运算符为 = != <> < > <= >=
 *   <值> := 数字（可带负号和小数点） | '单引号字符串'
 *   注意：中文弯引号 ‘ ’ 也按单引号处理（题目 PDF 中的示例用的是弯引号）。
 */
#ifndef POCKETDB_PARSER_H
#define POCKETDB_PARSER_H

#include "common.h"

#define MAX_TOKENS 128  /* 一条命令最多切出的 token 个数 */

/*
 * 词法单元的种类。
 * 注意：不能叫 TokenType —— windows.h 里已经有同名的东西，
 *       哪个文件同时包含两个头文件就会编译失败，所以改名为 TokenKind。
 */
typedef enum {
    TOK_WORD,     /* 关键字或名字，如 select、user、math */
    TOK_NUMBER,   /* 数字，如 90、-3、92.5 */
    TOK_STRING,   /* 单引号字符串，text 中不含引号 */
    TOK_SYMBOL,   /* 符号：( ) , * = != <> < > <= >= */
    TOK_END       /* 结束标记，放在 token 序列最后，方便判断 */
} TokenKind;

/* 一个词法单元 */
typedef struct {
    TokenKind kind;
    char text[MAX_STRING_LEN + 1];
} Token;

/*
 * 判断 s 开头是不是一个单引号，返回这个引号占的字节数：
 *   英文单引号 '            -> 1
 *   中文弯引号 ‘ 或 ’（UTF-8）-> 3
 *   不是引号               -> 0
 * cli 切分命令时也要用它，所以放在头文件里公开。
 */
int quoteLength(const char* s);

/*
 * 词法分析：把命令字符串切成 token 序列，最后一个 token 为 TOK_END。
 *   sql       输入的命令
 *   tokens    输出数组，至少能放 maxTokens 个
 *   maxTokens 数组容量
 *   err       出错时写入原因（如引号不配对、token 过多、字符串过长）
 * 返回 token 个数（含 TOK_END）；出错返回 -1。
 */
int tokenize(const char* sql, Token tokens[], int maxTokens, char err[MAX_MSG_LEN]);

/* 语法分析：把一条命令解析到 *cmd。语法错误时 cmd->type 为 CMD_INVALID，原因在 cmd->errorMsg */
void parseCommand(const char* sql, Command* cmd);

#endif /* POCKETDB_PARSER_H */
