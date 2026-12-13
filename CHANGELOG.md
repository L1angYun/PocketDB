# 更新日志

本项目的版本号遵循 [SemVer](https://semver.org/lang/zh-CN/)，日志格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)。

## [未发布]

### 新增

- 解析层：词法分析 `tokenize`，支持中文弯引号字符串、带符号的小数、双字符运算符
- 解析层：语法分析支持 `create/drop database`、`use`、`create/drop/info table`、`insert`、`update`、`delete`、`select`，以及 `where` 条件和 `order by`
- 命令行：支持 `--` 注释；中文弯引号内的分号不再被当作命令结束；输入结束时提示没写分号的命令
- 解析层单元测试 `tests/test_parser.c`，`build.bat` 同时生成 `build\test_parser.exe`

### 修复

- `TokenType` 与 `windows.h` 中的同名定义冲突，改名为 `TokenKind`

## [0.1.0] - 2026-12-03

### 新增

- 项目骨架（C11）：`cli`、`parser`、`executor`、`storage` 四个模块，以及公共定义 `common.h/.c`
- 表文件 `.tbl` 的二进制格式设计（见 `src/storage.h`）
- 命令行参数：`-d` 数据目录、`-f` 脚本文件、`-v` 版本、`-h` 帮助
- 交互式命令循环：按分号切分命令，支持一条命令跨多行输入，超长命令报错
- 测试脚本 `tests/basic.sql`
- 构建脚本 `build.bat` 和 `CMakeLists.txt`
