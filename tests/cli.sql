-- 命令切分测试（cli.c）：检查命令有没有在正确的位置断开，看回显即可。
-- 注释里的分号 ; 和单引号 ' 都不起作用，前两行不应该有任何输出。

-- 1. 一行多条命令，空命令忽略：应回显 2 条
use a; ; use b;

-- 2. 一条命令跨多行，中间夹着注释：应回显 1 条，注释不出现
select id,  -- 学号
       name
from user;

-- 3. 英文引号、中文弯引号里的分号和 -- 都是普通文字：应回显 2 条，内容完整
insert into user set name='a;b--c';
insert into user set name=‘a;b--c’;

-- 4. 负数不是注释：应回显 1 条
insert into user set math=-5;

-- 5. 最后一条没写分号：应提示未执行
use c
