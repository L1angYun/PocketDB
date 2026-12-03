# PocketDB

A lightweight file-based database with a SQLite-style command-line interface, written in C.

《程序设计基础》综合大作业：文件数据库系统设计与实现。

## 编译与运行

需要 gcc（MinGW-w64，支持 C11）。

```powershell
.\build.bat                                # 编译，生成 build\pocketdb.exe
.\build\pocketdb.exe                       # 交互模式
.\build\pocketdb.exe -f tests\basic.sql    # 执行测试脚本
.\build\pocketdb.exe -d mydata             # 指定数据目录（默认 data）
.\build\pocketdb.exe -v                    # 查看版本
```

也提供了 `CMakeLists.txt`，可以用 VS / CLion 打开。注意：路径中含中文时，CMake + MinGW Makefiles 会构建失败，这种情况请用 `build.bat`。

## 支持的命令

所有命令以分号结尾，大小写不敏感，`[]` 表示可选。

```sql
create database <库名>;
drop database <库名>;
use <库名>;

create table <表名> (<类型> <字段名>, ...);     -- 类型：int / float / string
drop table <表名>;
info table <表名>;

insert into <表名> set <字段>=<值>, ...;
delete from <表名> [where <条件>];
update <表名> set <字段>=<值>, ... [where <条件>];
select * | <字段>, ... from <表名> [where <条件>] [order by <字段> [asc|desc]];

exit;
```

- 条件写法：`math<60`，多个条件用 `and` / `or` 连接，`and` 优先于 `or`。
- 运算符：`=  !=  <>  <  >  <=  >=`
- 字符串值用单引号：`id='210001'`
- 限制：每个库最多 10 张表；每张表最多 10 个字段、1000 条记录；名字最长 31 个字符，字符串值最长 63 个字符。

## 目录结构

```
src/
  common.h/.c     公共类型、常量、字符串工具（三人共同维护）
  main.c          程序入口、命令行参数          —— 成员 B
  cli.h/.c        命令循环、按分号切分命令      —— 成员 B
  parser.h/.c     词法 / 语法分析 -> Command   —— 成员 B
  executor.h/.c   执行命令、条件、排序、输出    —— 成员 C
  storage.h/.c    数据库目录、表文件读写        —— 成员 A
tests/
  basic.sql       题目示例命令的测试脚本
```

一条命令的处理流程：

```
输入 --> cli（按分号切分） --> parser（得到 Command） --> executor（执行） --> storage（读写 .tbl 文件）
```

表文件（`.tbl`）的二进制格式写在 `src/storage.h` 开头的注释里。

## 分工

| 成员 | 模块 | 内容 |
|---|---|---|
| A | 存储层 | 库目录的建立和删除、表文件格式与读写、create/drop database、use、create/drop table、表数/字段数/记录数上限检查 |
| B | 解析层 | 命令循环、命令行参数、词法分析（含引号、负数、双字符运算符）、各命令的语法分析、语法报错 |
| C | 执行层 | insert / delete / update / select、类型校验与转换、where 求值、order by 排序、info table 与查询结果的表格输出 |

三人共同负责：`common.h` 的修改（需先商量）、各自模块的测试脚本、报告中自己模块的章节。

## 开发约定

1. **只改自己负责的文件**，需要改 `common.h` 或别人的接口时先在群里说。
2. 每次开始写代码前先 `git pull`，写完一个小功能就提交、推送。
3. 提交信息遵循 Conventional Commits，见下文「提交规范」。
4. 注释量要求不低于 30%：每个文件开头写文件说明，每个函数前写功能、参数、返回值，关键步骤写行内注释。
5. 每个对外函数开头都要检查参数（空指针、空名字、超长、越界、类型不符等），出错时返回 `makeError("原因")`。
6. 字符串一律用 `copyString` 复制，不用 `strcpy`；`Table` 很大，不要定义成局部变量。
7. 每人每周至少提交一次（评分要求总次数不少于 5 次）。

## 提交规范

遵循 [Conventional Commits](https://www.conventionalcommits.org/zh-hans/v1.0.0/)。格式：`<类型>(<范围>): <说明>`，类型和范围用英文小写，说明可以用中文。

| 类型 | 用途 | 示例 |
|---|---|---|
| `feat` | 新功能 | `feat(storage): 实现 createTable 写入文件头` |
| `fix` | 修 bug | `fix(parser): 修复负数被拆成两个 token` |
| `docs` | 只改文档或注释 | `docs(executor): 补充 where 求值的注释` |
| `test` | 测试脚本 | `test: 增加 order by 降序用例` |
| `refactor` | 重构，不改功能 | `refactor(cli): 拆出 runOneCommand` |
| `chore` | 构建、配置、版本号等杂项 | `chore: 发布 0.2.0` |

范围取模块名：`storage`、`parser`、`cli`、`executor`、`common`；涉及多个模块时可以省略范围。

## 版本号

遵循 [SemVer](https://semver.org/lang/zh-CN/)：`主版本.次版本.修订号`。

- 开发阶段用 `0.x.y`；验收时发布 `1.0.0`。
- 新增功能升次版本号（`0.2.0`），只修 bug 升修订号（`0.2.1`）。
- 发布时同时改三处：`src/common.h` 的 `POCKETDB_VERSION`、`CMakeLists.txt` 的 `VERSION`、`CHANGELOG.md`，提交后打标签 `vX.Y.Z`。

| 版本 | 内容 |
|---|---|
| 0.1.0 | 项目骨架、模块接口 ✅ |
| 0.2.0 | 三个模块各自完成 |
| 0.3.0 | 联调通过 `tests/basic.sql` |
| 1.0.0 | 验收版 |

## 进度

| 周 | 日期 | 目标 |
|---|---|---|
| 1 | 12/3 – 12/9 | 定接口、搭骨架、能编译 ✅ |
| 2 | 12/10 – 12/16 | 各模块独立完成并自测 |
| 3 | 12/17 – 12/23 | 联调，跑通 `tests/basic.sql`，补边界情况 |
| 4 | 12/24 – 12/30 | 补注释、写报告、准备讲解 |
