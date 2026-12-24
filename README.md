# PocketDB

A lightweight file-based database with a SQLite-style command-line interface, written in C.

《程序设计基础》综合大作业：文件数据库系统设计与实现。

## 编译与运行

需要 gcc（MinGW-w64）。

```powershell
.\build.bat                                # 编译，生成 build\pocketdb.exe
.\build\pocketdb.exe                       # 交互模式
.\build\pocketdb.exe -f tests\basic.sql    # 执行脚本
```

其他参数：`-d <目录>` 指定数据目录（默认 `data`），`-v` 版本，`-h` 帮助。
路径含中文时 CMake + MinGW 会构建失败，请用 `build.bat`。

## 命令

以分号结尾，大小写不敏感，`--` 到行尾为注释，`[]` 表示可选。

```sql
create database <库>;    drop database <库>;    use <库>;
create table <表> (<int|float|string> <字段>, ...);
drop table <表>;         info table <表>;
insert into <表> set <字段>=<值>, ...;
delete from <表> [where <条件>];
update <表> set <字段>=<值>, ... [where <条件>];
select *|<字段>, ... from <表> [where <条件>] [order by <字段> [asc|desc]];
exit;
```

条件如 `math<60 and id='210001'`，支持 `= != <> < > <= >=`，`and` 优先于 `or`。
限制：每库 10 张表，每表 10 个字段、1000 条记录。

## 结构与分工

```
cli（切分命令） -> parser（解析成 Command） -> executor（执行） -> storage（读写 .tbl）
```

| 成员 | 姓名 | 学号 | Git 账号 | 文件 | 负责 |
|---|---|---|---|---|---|
| A | 颜文琪 | 26039100130 | cathy-brooks-2026 | `storage.h/.c` | 库目录、表文件格式与读写（格式见 `storage.h` 注释） |
| B | 柳宇泽 | 26069100013 | L1angYun | `main.c` `cli.h/.c` `parser.h/.c` | 命令行参数、命令循环、词法与语法分析 |
| C | 吴天宇 | 26030180018 | quqi-34 | `executor.h/.c` | 增删改查、类型校验、where、排序、结果输出 |
| 共同 | 全员 | | | `common.h/.c` | 公共类型与工具，改动前先商量 |

## 开发约定

- 只改自己的文件；写代码前 `git pull`，完成一个小功能就提交推送，每人每周至少一次。
- 注释量 ≥ 30%；对外函数开头检查参数；字符串用 `copyString`；`Table` 不要定义成局部变量。
- 提交信息遵循 [Conventional Commits](https://www.conventionalcommits.org/zh-hans/v1.0.0/)：`feat(storage): 实现 createTable`。
  类型用 `feat` `fix` `docs` `test` `refactor` `chore`，范围取模块名。
- 版本号遵循 [SemVer](https://semver.org/lang/zh-CN/)，发布时同步 `common.h`、`CMakeLists.txt`、`CHANGELOG.md` 并打标签 `vX.Y.Z`。

| 版本 | 目标 | 时间 |
|---|---|---|
| 0.1.0 | 骨架与接口 ✅ | 12/3 – 12/9 |
| 0.2.0 | 各模块独立完成 | 12/10 – 12/16 |
| 0.3.0 | 联调通过 `tests/basic.sql` | 12/17 – 12/23 |
| 1.0.0 | 注释、报告、验收 | 12/24 – 12/30 |

## 许可证

[GPL-3.0](LICENSE)
