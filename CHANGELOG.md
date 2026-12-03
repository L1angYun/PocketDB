# 更新日志

本项目的版本号遵循 [SemVer](https://semver.org/lang/zh-CN/)，日志格式参考 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)。

## [未发布]

## [0.1.0] - 2026-12-03

### 新增

- 项目骨架（C11）：`cli`、`parser`、`executor`、`storage` 四个模块，以及公共定义 `common.h/.c`
- 表文件 `.tbl` 的二进制格式设计（见 `src/storage.h`）
- 命令行参数：`-d` 数据目录、`-f` 脚本文件、`-v` 版本、`-h` 帮助
- 交互式命令循环：按分号切分命令，支持一条命令跨多行输入，超长命令报错
- 测试脚本 `tests/basic.sql`
- 构建脚本 `build.bat` 和 `CMakeLists.txt`
