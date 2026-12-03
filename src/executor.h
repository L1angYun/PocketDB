/*
 * 文件名：executor.h
 * 模块  ：执行层（负责人：成员 C）
 * 功能  ：执行 parser 产生的 Command，调用 storage 完成读写，并把结果输出到屏幕。
 *
 * 各命令的执行方式：
 *   create/drop database、use、create/drop table  -> 直接调用 storage 对应函数
 *   info table -> loadTable 后打印字段名、字段类型、记录数
 *   insert     -> 对照字段类型把 Literal 转成 Value（没赋值的字段取默认值：0 / 0.0 / 空串）
 *                 -> appendRecord
 *   delete     -> loadTable -> 删除满足 where 的记录 -> saveTable，输出删除条数
 *   update     -> loadTable -> 修改满足 where 的记录 -> saveTable，输出修改条数
 *   select     -> loadTable -> 过滤 -> 排序 -> 只取需要的字段 -> 表格形式输出
 *
 * 需要做的检查（参数安全性）：
 *   - 字段名是否存在；同一字段是否被重复赋值
 *   - 值类型是否匹配：int 字段不能写 92.5 或 'abc'；string 字段的值必须带单引号
 *   - 数字转换用 strtol / strtod，并检查是否整个字符串都被转换（防止 "12abc"）
 *   - where 中 string 字段只能与带引号的值比较，数值字段只能与数字比较
 */
#ifndef POCKETDB_EXECUTOR_H
#define POCKETDB_EXECUTOR_H

#include "common.h"

/* 执行一条命令。查询结果直接打印；返回值中的 message 由调用者（cli）负责打印 */
Result execute(const Command* cmd);

#endif /* POCKETDB_EXECUTOR_H */
