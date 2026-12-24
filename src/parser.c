/*
 * 文件名：parser.c
 * 模块  ：解析层（负责人：成员 B）
 * 功能  ：实现词法分析 tokenize 和语法分析 parseCommand。
 *
 * 整体思路：
 *   第一步 词法分析：把 "select id from user where math<60" 这样的字符串
 *          切成一个个“词”（token）：select / id / from / user / where / math / < / 60。
 *   第二步 语法分析：用一个下标 pos 从左往右看这些词，按语法规则检查顺序是否正确，
 *          同时把表名、字段、条件等填进 Command 结构体。
 *
 * 当前状态：词法分析和全部命令的语法分析都已完成。
 */
#include "parser.h"

#include <ctype.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

/* ========================================================================
 *                              词法分析
 * ======================================================================== */

/* 说明见 parser.h。返回长度而不是 true/false，是因为两种引号字节数不同，调用者要靠它跳过引号 */
int quoteLength(const char* s) {
    if (s == NULL) {
        return 0;
    }
    /* 英文单引号 */
    if (s[0] == '\'') {
        return 1;
    }
    /* 中文弯引号：‘ 编码为 E2 80 98，’ 编码为 E2 80 99。
     * 逐字节比较；若 s[1] 是 '\0'，第二个判断就不成立，不会读越界 */
    if ((unsigned char)s[0] == 0xE2 && (unsigned char)s[1] == 0x80 &&
        ((unsigned char)s[2] == 0x98 || (unsigned char)s[2] == 0x99)) {
        return 3;
    }
    return 0;
}

/*
 * 判断 s 开头是否是一个数字的开始。合法的开头有：
 *   5      .5      -5      -.5      +5
 */
static bool startsNumber(const char* s) {
    if (isdigit((unsigned char)s[0])) {
        return true;
    }
    if (s[0] == '.' && isdigit((unsigned char)s[1])) {
        return true;
    }
    /* 正负号后面必须紧跟数字，单独一个 - 或 + 不算数字 */
    if (s[0] == '-' || s[0] == '+') {
        return isdigit((unsigned char)s[1]) || (s[1] == '.' && isdigit((unsigned char)s[2]));
    }
    return false;
}

/*
 * 往 tokens 数组末尾追加一个 token。
 *   start / len  token 文本在原字符串中的起点和长度
 * 返回 false 表示出错（token 太多或文本太长），原因写入 err。
 */
static bool addToken(Token tokens[], int* count, int maxTokens, TokenKind kind,
                     const char* start, size_t len, char err[MAX_MSG_LEN]) {
    /* 最后一格要留给 TOK_END，所以普通 token 最多 maxTokens - 1 个 */
    if (*count >= maxTokens - 1) {
        snprintf(err, MAX_MSG_LEN, "命令过长：最多只能包含 %d 个词", maxTokens - 1);
        return false;
    }
    /* text 数组长度为 MAX_STRING_LEN + 1，超长要报错，不能截断 */
    if (len > MAX_STRING_LEN) {
        snprintf(err, MAX_MSG_LEN, "单词或字符串过长（最多 %d 字节）：%.20s...", MAX_STRING_LEN, start);
        return false;
    }
    tokens[*count].kind = kind;
    memcpy(tokens[*count].text, start, len);
    tokens[*count].text[len] = '\0';
    (*count)++;
    return true;
}

/*
 * 词法分析的主体是一个大循环：每一轮看当前字符属于哪一类，切出一个完整的 token，
 * 再把 i 移到它的后面。七类情况用 continue 隔开，走到最后一类说明字符不认识。
 */
int tokenize(const char* sql, Token tokens[], int maxTokens, char err[MAX_MSG_LEN]) {
    int count = 0;  /* 已切出的 token 个数 */
    size_t i = 0;   /* 当前扫描到 sql 的第几个字节 */

    /* 参数检查 */
    if (err == NULL) {
        return -1;
    }
    err[0] = '\0';
    if (sql == NULL || tokens == NULL || maxTokens < 1) {
        copyString(err, MAX_MSG_LEN, "tokenize 参数无效");
        return -1;
    }

    while (sql[i] != '\0') {
        unsigned char c = (unsigned char)sql[i];
        size_t start = i;  /* 当前 token 的起点 */
        int q;             /* 引号长度 */

        /* 1. 空白字符：跳过 */
        if (isspace(c)) {
            i++;
            continue;
        }

        /* 2. 单词：字母或下划线开头，后面跟字母、数字、下划线 */
        if (isalpha(c) || c == '_') {
            while (isalnum((unsigned char)sql[i]) || sql[i] == '_') {
                i++;
            }
            if (!addToken(tokens, &count, maxTokens, TOK_WORD, sql + start, i - start, err)) {
                return -1;
            }
            continue;
        }

        /* 3. 数字：可选正负号 + 数字，最多一个小数点 */
        if (startsNumber(sql + i)) {
            bool seenDot = false;  /* 是否已经遇到过小数点，用来保证最多只有一个 */
            if (sql[i] == '-' || sql[i] == '+') {
                i++;
            }
            while (isdigit((unsigned char)sql[i]) || (sql[i] == '.' && !seenDot)) {
                if (sql[i] == '.') {
                    seenDot = true;
                }
                i++;
            }
            /* 数字后面紧跟字母、下划线或第二个小数点，说明写错了，如 12abc、1.2.3 */
            if (isalpha((unsigned char)sql[i]) || sql[i] == '_' || sql[i] == '.') {
                while (isalnum((unsigned char)sql[i]) || sql[i] == '_' || sql[i] == '.') {
                    i++;
                }
                snprintf(err, MAX_MSG_LEN, "非法的数字：%.*s", (int)(i - start), sql + start);
                return -1;
            }
            if (!addToken(tokens, &count, maxTokens, TOK_NUMBER, sql + start, i - start, err)) {
                return -1;
            }
            continue;
        }

        /* 4. 字符串：从一个引号读到下一个引号，引号本身不放进 token */
        q = quoteLength(sql + i);
        if (q > 0) {
            size_t contentStart = i + (size_t)q;  /* 跳过开头的引号 */
            int closeLen = 0;                     /* 结尾引号占的字节数 */
            i = contentStart;
            /* 一直往后找，直到遇到引号（英文、中文都可以），或者命令结束 */
            while (sql[i] != '\0' && (closeLen = quoteLength(sql + i)) == 0) {
                i++;
            }
            if (sql[i] == '\0') {
                copyString(err, MAX_MSG_LEN, "字符串缺少结束的单引号");
                return -1;
            }
            if (!addToken(tokens, &count, maxTokens, TOK_STRING, sql + contentStart, i - contentStart, err)) {
                return -1;
            }
            i += (size_t)closeLen;  /* 跳过结尾的引号 */
            continue;
        }

        /* 5. 两个字符的运算符：<=  <>  >=  != */
        if ((c == '<' && (sql[i + 1] == '=' || sql[i + 1] == '>')) ||
            ((c == '>' || c == '!') && sql[i + 1] == '=')) {
            if (!addToken(tokens, &count, maxTokens, TOK_SYMBOL, sql + i, 2, err)) {
                return -1;
            }
            i += 2;
            continue;
        }

        /* 6. 一个字符的符号：( ) , * = < > */
        if (strchr("(),*=<>", c) != NULL) {
            if (!addToken(tokens, &count, maxTokens, TOK_SYMBOL, sql + i, 1, err)) {
                return -1;
            }
            i++;
            continue;
        }

        /* 7. 其他字符都不认识。大于 0x7F 的是中文等非 ASCII 字符 */
        if (c > 0x7F) {
            copyString(err, MAX_MSG_LEN, "名字和关键字只能使用英文字母、数字和下划线，中文请写在单引号内");
        } else {
            snprintf(err, MAX_MSG_LEN, "无法识别的字符：%c", c);
        }
        return -1;
    }

    /* 末尾追加结束标记。addToken 保证了这里一定还有空位 */
    tokens[count].kind = TOK_END;
    tokens[count].text[0] = '\0';
    count++;
    return count;
}

/* ========================================================================
 *                              语法分析
 * ========================================================================
 *
 * 方法：递归下降。每条语法规则写成一个函数，函数里按规则的顺序一个词一个词地检查。
 * 函数分五组，从下往上搭起来：
 *   第一组 基础工具        current / fail / failExpected / isKeyword / isSymbol
 *   第二组 accept/expect  认一个关键字、符号、名字、值，或检查命令已结束
 *   第三组 公共片段        字段类型、set 部分、where 部分
 *   第四组 每种命令一个函数 parseCreate、parseInsert ……
 *   第五组 总入口          parseStatement 看第一个词分派；parseCommand 对外
 *
 * 例：insert into user set id='1', math=90
 *   tokenize 之后：insert | into | user | set | id | = | 1 | , | math | = | 90 | END
 *   parseStatement   吃掉 insert，交给 parseInsert
 *   parseInsert      expectKeyword(into)  -> 吃掉 into
 *                    expectName           -> 吃掉 user，cmd->name = "user"
 *                    expectKeyword(set)   -> 吃掉 set
 *                    parseAssignments     -> 吃掉 id = 1，看到逗号，再吃掉 math = 90，
 *                                            后面没有逗号了，循环结束
 *                    expectEnd            -> 当前是 END，成功
 *   如果写成 insert user set ...，expectKeyword(into) 看到的是 user，
 *   就报“应为关键字 into，实际是 'user'”。
 */

/*
 * 语法分析时的全部状态。
 *   tokens  词法分析的结果，最后一个一定是 TOK_END
 *   pos     当前看到第几个 token。
 *           规则：只有“认出”一个 token 之后才 pos++。
 *           所以一旦出错，tokens[pos] 恰好就是出问题的那个词，写错误提示很方便。
 *   cmd     解析结果写到这里
 *
 * 下面所有解析函数都返回 bool：true 表示成功；false 表示出错，原因已写进 cmd->errorMsg。
 * 调用者只要看到 false 就立刻 return false，错误会一层层传回 parseCommand。
 */
typedef struct {
    const Token* tokens;
    int pos;
    Command* cmd;
} Parser;

/* ---------------- 第一组：基础工具 ---------------- */

/* 返回当前正在看的 token（不移动 pos） */
static const Token* current(const Parser* p) {
    return &p->tokens[p->pos];
}

/*
 * 记录一条错误信息，用法和 printf 一样，总是返回 false。
 * 这样出错的地方可以直接写：return fail(p, "...");
 */
static bool fail(Parser* p, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vsnprintf(p->cmd->errorMsg, MAX_MSG_LEN, fmt, args);
    va_end(args);
    return false;
}

/*
 * “这里应该是 X，但实际不是”这一类错误的统一写法。
 * 会自动带上实际看到的词，例如：应为关键字 into，实际是 'user'
 */
static bool failExpected(Parser* p, const char* expected) {
    const Token* t = current(p);
    if (t->kind == TOK_END) {
        return fail(p, "应为%s，但命令已经结束", expected);
    }
    return fail(p, "应为%s，实际是 '%s'", expected, t->text);
}

/* 判断 t 是不是关键字 kw（不区分大小写） */
static bool isKeyword(const Token* t, const char* kw) {
    return t->kind == TOK_WORD && equalsIgnoreCase(t->text, kw);
}

/* 判断 t 是不是符号 sym，如 "("、","、"=" */
static bool isSymbol(const Token* t, const char* sym) {
    return t->kind == TOK_SYMBOL && strcmp(t->text, sym) == 0;
}

/* ---------------- 第二组：accept / expect ----------------
 * accept：当前词“是”就吃掉它并返回 true；“不是”就什么都不做，返回 false。
 *         用于可有可无的部分，比如逗号（有逗号就继续读下一个）。
 * expect：当前词“必须是”，不是就报错。用于语法里一定要出现的部分。
 */

static bool acceptKeyword(Parser* p, const char* kw) {
    if (isKeyword(current(p), kw)) {
        p->pos++;
        return true;
    }
    return false;
}

static bool expectKeyword(Parser* p, const char* kw) {
    char expected[64];
    if (acceptKeyword(p, kw)) {
        return true;
    }
    snprintf(expected, sizeof(expected), "关键字 %s", kw);
    return failExpected(p, expected);
}

static bool acceptSymbol(Parser* p, const char* sym) {
    if (isSymbol(current(p), sym)) {
        p->pos++;
        return true;
    }
    return false;
}

static bool expectSymbol(Parser* p, const char* sym) {
    char expected[64];
    if (acceptSymbol(p, sym)) {
        return true;
    }
    snprintf(expected, sizeof(expected), "符号 %s", sym);
    return failExpected(p, expected);
}

/*
 * 读一个名字（库名、表名、字段名），检查长度后转成小写存进 dst。
 *   dst   至少 MAX_NAME_LEN + 1 字节
 *   what  名字的用途，只用于错误提示，如 "表名"
 * 名字只能由字母、数字、下划线组成 —— 这一点 tokenize 已经保证了（TOK_WORD）。
 */
static bool expectName(Parser* p, char* dst, const char* what) {
    const Token* t = current(p);
    if (t->kind != TOK_WORD) {
        return failExpected(p, what);
    }
    if (strlen(t->text) > MAX_NAME_LEN) {
        return fail(p, "%s过长（最多 %d 个字符）：%s", what, MAX_NAME_LEN, t->text);
    }
    copyString(dst, MAX_NAME_LEN + 1, t->text);
    toLowerInPlace(dst);  /* 约定：名字统一小写，User 和 user 是同一张表 */
    p->pos++;
    return true;
}

/* 检查命令已经结束，后面不能再有多余的词，如 "use school abc" */
static bool expectEnd(Parser* p) {
    const Token* t = current(p);
    if (t->kind != TOK_END) {
        return fail(p, "命令末尾有多余的内容：'%s'", t->text);
    }
    return true;
}

/*
 * 读一个值：数字或单引号字符串，存进 lit。
 * 这里不判断类型对不对（parser 不知道表结构），只记下“有没有引号”，交给 executor 判断。
 */
static bool parseLiteral(Parser* p, Literal* lit) {
    const Token* t = current(p);
    /* 不带引号的单词不算值，所以 name=liming 会报错，必须写成 name='liming' */
    if (t->kind != TOK_NUMBER && t->kind != TOK_STRING) {
        return failExpected(p, "一个值（数字或单引号字符串）");
    }
    copyString(lit->text, sizeof(lit->text), t->text);  /* 两边长度上限相同，不会截断 */
    lit->quoted = (t->kind == TOK_STRING);
    p->pos++;
    return true;
}

/* ---------------- 第三组：几个命令共用的片段 ---------------- */

/* 读一个字段类型：int / float / string */
static bool parseColumnType(Parser* p, ColumnType* type) {
    if (acceptKeyword(p, "int")) {
        *type = TYPE_INT;
    } else if (acceptKeyword(p, "float")) {
        *type = TYPE_FLOAT;
    } else if (acceptKeyword(p, "string")) {
        *type = TYPE_STRING;
    } else {
        return failExpected(p, "字段类型 int、float 或 string");
    }
    return true;
}

/*
 * 读 set 后面的部分：<字段>=<值>, <字段>=<值>, ...
 * insert 和 update 都用它。结果放进 cmd->assignments。
 */
static bool parseAssignments(Parser* p) {
    Command* cmd = p->cmd;
    do {
        Assignment* a;
        int k;
        /* 先检查数组还有没有空位，再往里写 */
        if (cmd->assignmentCount >= MAX_COLUMNS) {
            return fail(p, "set 后面最多只能有 %d 个字段", MAX_COLUMNS);
        }
        a = &cmd->assignments[cmd->assignmentCount];

        if (!expectName(p, a->column, "字段名")) {
            return false;
        }
        /* 同一个字段不能赋值两次，如 set a=1, a=2 */
        for (k = 0; k < cmd->assignmentCount; k++) {
            if (strcmp(cmd->assignments[k].column, a->column) == 0) {
                return fail(p, "字段 %s 被重复赋值", a->column);
            }
        }
        if (!expectSymbol(p, "=") || !parseLiteral(p, &a->value)) {
            return false;
        }
        cmd->assignmentCount++;
    } while (acceptSymbol(p, ","));  /* 有逗号说明后面还有下一个 */
    return true;
}

/*
 * 读 where 后面的条件：<字段> <运算符> <值> { and|or <字段> <运算符> <值> }
 * 结果放进 *where。and 优先于 or 的求值由 executor 负责，这里只按顺序把条件和 and/or 记下来。
 * 例：a=1 and b<2 or c>3  ->  conditions = [a=1, b<2, c>3]，logicOps = [AND, OR]
 */
static bool parseWhere(Parser* p, WhereClause* where) {
    where->conditionCount = 0;
    int logicIdx = 0;  /* 已经记下几个 and/or，也是下一个要写入 logicOps 的位置 */

    /* 每一轮读一个条件。读完如果后面是 and/or，就再来一轮 */
    while (true) {
        /* 写数组之前先检查还有没有空位，防止越界 */
        if (where->conditionCount >= MAX_CONDITIONS) {
            return fail(p, "条件数量超过了系统限制");
        }

        /* cond 指向数组里的下一个空位，下面直接往里填 */
        Condition* cond = &where->conditions[where->conditionCount];
        
        /* 1. 字段名。字段是否真的存在由 executor 检查，parser 不知道表结构 */
        if (!expectName(p, cond->column, "条件字段名")) return false;

        /* 2. 比较运算符：把符号文字转成枚举，executor 就不用再比较字符串。
         *    判断的先后顺序不影响结果：tokenize 已经把 <= 切成一个完整的 token，不会和 < 混淆 */
        if (acceptSymbol(p, "=")) cond->op = OP_EQ;
        else if (acceptSymbol(p, "!=") || acceptSymbol(p, "<>")) cond->op = OP_NE;  /* 两种写法都表示不等于 */
        else if (acceptSymbol(p, "<=")) cond->op = OP_LE;
        else if (acceptSymbol(p, ">=")) cond->op = OP_GE;
        else if (acceptSymbol(p, "<")) cond->op = OP_LT;
        else if (acceptSymbol(p, ">")) cond->op = OP_GT;
        else return failExpected(p, "比较运算符（= != <> < > <= >=）");

        /* 3. 值 */
        if (!parseLiteral(p, &cond->value)) return false;

        /* 三部分都读成功了，这个条件才算数 */
        where->conditionCount++;

        /* 4. 看后面有没有 and / or。n 个条件之间最多有 n-1 个连接词，所以上限是 MAX_CONDITIONS - 1 */
        if (acceptKeyword(p, "and")) {
            if (logicIdx >= MAX_CONDITIONS - 1) return fail(p, "逻辑符过多");
            where->logicOps[logicIdx++] = LOGIC_AND;
        } else if (acceptKeyword(p, "or")) {
            if (logicIdx >= MAX_CONDITIONS - 1) return fail(p, "逻辑符过多");
            where->logicOps[logicIdx++] = LOGIC_OR;
        } else {
            break;  /* 既不是 and 也不是 or，说明条件结束了 */
        }
    }
    return true;
}

/* ---------------- 第四组：每种命令一个函数 ----------------
 * 进入这些函数时，命令开头的关键字（create、drop……）已经被吃掉了。
 */

/* create table <表> (<类型> <字段>, ...)  —— 进入时 "create table" 已被吃掉 */
static bool parseCreateTable(Parser* p) {
    Command* cmd = p->cmd;
    cmd->type = CMD_CREATE_TABLE;

    if (!expectName(p, cmd->name, "表名") || !expectSymbol(p, "(")) {
        return false;
    }
    do {
        Column* col;
        int k;
        if (cmd->columnCount >= MAX_COLUMNS) {
            return fail(p, "一张表最多只能有 %d 个字段", MAX_COLUMNS);
        }
        col = &cmd->columns[cmd->columnCount];

        if (!parseColumnType(p, &col->type) || !expectName(p, col->name, "字段名")) {
            return false;
        }
        /* 字段名不能重复 */
        for (k = 0; k < cmd->columnCount; k++) {
            if (strcmp(cmd->columns[k].name, col->name) == 0) {
                return fail(p, "字段名 %s 重复", col->name);
            }
        }
        cmd->columnCount++;
    } while (acceptSymbol(p, ","));

    return expectSymbol(p, ")") && expectEnd(p);
}

/* create database <库>  或  create table ... */
static bool parseCreate(Parser* p) {
    if (acceptKeyword(p, "database")) {
        p->cmd->type = CMD_CREATE_DATABASE;
        return expectName(p, p->cmd->name, "库名") && expectEnd(p);
    }
    if (acceptKeyword(p, "table")) {
        return parseCreateTable(p);
    }
    return failExpected(p, "关键字 database 或 table");
}

/* drop database <库>  或  drop table <表> */
static bool parseDrop(Parser* p) {
    if (acceptKeyword(p, "database")) {
        p->cmd->type = CMD_DROP_DATABASE;
        return expectName(p, p->cmd->name, "库名") && expectEnd(p);
    }
    if (acceptKeyword(p, "table")) {
        p->cmd->type = CMD_DROP_TABLE;
        return expectName(p, p->cmd->name, "表名") && expectEnd(p);
    }
    return failExpected(p, "关键字 database 或 table");
}

/* use <库> */
static bool parseUse(Parser* p) {
    p->cmd->type = CMD_USE;
    return expectName(p, p->cmd->name, "库名") && expectEnd(p);
}

/* info table <表> */
static bool parseInfo(Parser* p) {
    p->cmd->type = CMD_INFO_TABLE;
    return expectKeyword(p, "table") && expectName(p, p->cmd->name, "表名") && expectEnd(p);
}

/* insert into <表> set <字段>=<值>, ... */
static bool parseInsert(Parser* p) {
    p->cmd->type = CMD_INSERT;
    return expectKeyword(p, "into") && expectName(p, p->cmd->name, "表名") &&
           expectKeyword(p, "set") && parseAssignments(p) && expectEnd(p);
}

/* update <表> set <字段>=<值>, ... [where <条件>] */
static bool parseUpdate(Parser* p) {
    Command* cmd = p->cmd;
    cmd->type = CMD_UPDATE;
    if (!expectName(p, cmd->name, "表名") || !expectKeyword(p, "set") || !parseAssignments(p)) {
        return false;
    }
    /* where 可有可无：有就解析，没有就表示修改全部记录 */
    if (acceptKeyword(p, "where") && !parseWhere(p, &cmd->where)) {
        return false;
    }
    return expectEnd(p);
}

/* delete from <表> [where <条件>]   没有 where 表示删除全部记录 */
static bool parseDelete(Parser* p) {
    p->cmd->type = CMD_DELETE;
    
    /* from <表> 必须有。|| 有短路效果：前一个失败了，后一个就不会执行 */
    if (!expectKeyword(p, "from") || !expectName(p, p->cmd->name, "表名")) {
        return false;
    }

    /* where 可有可无，所以用 accept 而不是 expect */
    if (acceptKeyword(p, "where")) {
        if (!parseWhere(p, &p->cmd->where)) {
            return false;
        }
    }

    return expectEnd(p);
}

/* select *|<字段>, ... from <表> [where <条件>] [order by <字段> [asc|desc]] */
static bool parseSelect(Parser* p) {
    p->cmd->type = CMD_SELECT;
    p->cmd->selectAll = false;
    p->cmd->selectCount = 0;
    p->cmd->hasOrderBy = false;

    /* 1. 要显示哪些字段：* 表示全部，否则是用逗号隔开的字段名 */
    if (acceptSymbol(p, "*")) {
        p->cmd->selectAll = true;
    } else {
        while (true) {
            /* 先检查空位，再把字段名写进 selectColumns 的下一格 */
            if (p->cmd->selectCount >= MAX_COLUMNS) return fail(p, "查询字段过多");
            if (!expectName(p, p->cmd->selectColumns[p->cmd->selectCount], "字段名")) return false;
            p->cmd->selectCount++;

            if (!acceptSymbol(p, ",")) break;  /* 没有逗号，说明字段列表结束 */
        }
    }

    /* 2. 从哪张表查，必须有 */
    if (!expectKeyword(p, "from") || !expectName(p, p->cmd->name, "表名")) {
        return false;
    }

    /* 3. 筛选条件，可有可无 */
    if (acceptKeyword(p, "where")) {
        if (!parseWhere(p, &p->cmd->where)) return false;
    }

    /* 4. 排序，可有可无。order 和 by 是两个词，有了 order 就必须有 by */
    if (acceptKeyword(p, "order")) {
        if (!expectKeyword(p, "by") || !expectName(p, p->cmd->orderColumn, "排序字段")) {
            return false;
        }
        p->cmd->hasOrderBy = true;
        p->cmd->orderDesc = false;  /* 不写方向时默认升序 */
        
        if (acceptKeyword(p, "asc")) {
            p->cmd->orderDesc = false;
        } else if (acceptKeyword(p, "desc")) {
            p->cmd->orderDesc = true;
        }
    }

    return expectEnd(p);
}

/* ---------------- 第五组：总入口 ---------------- */

/* 看第一个词决定是哪种命令，分派给对应的函数 */
static bool parseStatement(Parser* p) {
    const Token* first = current(p);

    /* 只有空白的命令（如单独一个分号）cli 已经跳过，这里再防一手 */
    if (first->kind == TOK_END) {
        return fail(p, "命令为空");
    }
    /* acceptKeyword 认出后会把这个关键字吃掉，所以下面各函数从第二个词开始看 */
    if (acceptKeyword(p, "create")) {          /* create database / create table */
        return parseCreate(p);
    }
    if (acceptKeyword(p, "drop")) {            /* drop database / drop table */
        return parseDrop(p);
    }
    if (acceptKeyword(p, "use")) {             /* use <库> */
        return parseUse(p);
    }
    if (acceptKeyword(p, "info")) {            /* info table <表> */
        return parseInfo(p);
    }
    if (acceptKeyword(p, "insert")) {          /* insert into <表> set ... */
        return parseInsert(p);
    }
    if (acceptKeyword(p, "update")) {          /* update <表> set ... [where ...] */
        return parseUpdate(p);
    }
    if (acceptKeyword(p, "delete")) {          /* delete from <表> [where ...] */
        return parseDelete(p);
    }
    if (acceptKeyword(p, "select")) {          /* select ... from <表> ... */
        return parseSelect(p);
    }
    if (acceptKeyword(p, "exit") || acceptKeyword(p, "quit")) {  /* 退出，后面不能再有内容 */
        p->cmd->type = CMD_EXIT;
        return expectEnd(p);
    }
    /* 第一个词不是任何已知命令 */
    return fail(p, "无法识别的命令：'%s'", first->text);
}

void parseCommand(const char* sql, Command* cmd) {
    /* token 数组约 8KB，用 static 避免占用栈空间。
     * 代价是 parseCommand 不能被同时调用两次（本程序是单线程，没关系） */
    static Token tokens[MAX_TOKENS];
    Parser p;

    /* 参数检查 */
    if (cmd == NULL) {
        return;
    }
    memset(cmd, 0, sizeof(*cmd));  /* 所有成员清零，未用到的部分保持为 0 */
    if (sql == NULL) {
        cmd->type = CMD_INVALID;
        copyString(cmd->errorMsg, sizeof(cmd->errorMsg), "命令为空");
        return;
    }

    /* 第一步：词法分析。出错时原因已写进 cmd->errorMsg */
    if (tokenize(sql, tokens, MAX_TOKENS, cmd->errorMsg) < 0) {
        cmd->type = CMD_INVALID;
        return;
    }

    /* 第二步：语法分析 */
    p.tokens = tokens;
    p.pos = 0;
    p.cmd = cmd;
    if (!parseStatement(&p)) {
        /* 出错时 cmd 里可能已经填了一半，executor 看到 CMD_INVALID 只会读 errorMsg */
        cmd->type = CMD_INVALID;
    }
}
