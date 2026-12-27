/*
 * 文件名：storage.c
 * 模块  ：存储层（负责人：成员 A）
 * 功能  ：实现 storage.h 中声明的数据库目录管理和表文件读写。
 *
 * 存储层实现说明
 *   - 创建和移除目录使用 _mkdir 和 _rmdir，检查目录类型使用 _stat 和 GetFileAttributesA。
 *     扫描库目录时用 FindFirstFileA 和 FindNextFileA 枚举文件，最后调用 FindClose。
 *     删库时先检查目录内容，再用 remove 删除普通表文件。
 *   - 二进制读写：fopen(path, "rb" / "wb" / "r+b") + fread / fwrite / fseek / fclose，
 *     每次 fopen 之后都要判断返回值是否为 NULL。
 *   - 路径拼接用 snprintf(path, sizeof(path), "%s/%s/%s.tbl", root, db, table)，
 *     并检查返回值是否 >= sizeof(path)（说明路径过长）。
 *   - 每个对外函数开头先检查参数（指针是否为 NULL、名字是否为空、是否过长、
 *     是否只含字母数字下划线、是否已选库等）。
 *
 * 当前状态：已完成数据库和空表管理；支持表记录读取、保存和追加。
 */
#include "storage.h"

#include <stdio.h>
#include <direct.h>
#include <io.h>
#include <errno.h>
#include <string.h>
#include <sys/stat.h>
#include <windows.h>
#include <ctype.h>

/* Windows 的保留设备名不能作为文件名（例如 CON、NUL、COM1）。 */
static bool reservedName(const char* name) {  /* 只用于落到磁盘上的库名和表名 */
    size_t len = strlen(name);  /* 设备名按完整名称匹配，不限制前缀 */
    return equalsIgnoreCase(name, "con") || equalsIgnoreCase(name, "prn") ||
        equalsIgnoreCase(name, "aux") || equalsIgnoreCase(name, "nul") ||
        (len == 4 && name[3] >= '1' && name[3] <= '9' &&  /* COM 和 LPT 只保留数字后缀 1 到 9，不能误拒绝 COM10。 */
         ((tolower((unsigned char)name[0]) == 'c' &&
           tolower((unsigned char)name[1]) == 'o' && tolower((unsigned char)name[2]) == 'm') ||
          (tolower((unsigned char)name[0]) == 'l' &&
           tolower((unsigned char)name[1]) == 'p' && tolower((unsigned char)name[2]) == 't')));
}

/* 数据根目录，默认 data */
static char g_dataRoot[256] = "data";

/* 当前选中的数据库名，空字符串表示还没有 use 任何库 */
static char g_currentDb[MAX_NAME_LEN + 1] = "";

/* setDataRoot 没有返回值，保存初始化错误，供后续操作报告。 */
static char g_rootError[MAX_MSG_LEN] = "";

/* 库名只能包含英文字母、数字和下划线，禁止路径分隔符和 ..。 */
static bool validIdentifier(const char* name) {  /* 字段名也使用这套基本字符规则 */
    size_t i;
    if (name == NULL || name[0] == '\0') {  /* 空指针必须先于首字符检查 */
        return false;
    }
    for (i = 0; name[i] != '\0'; i++) {  /* 逐字符处理，不接受路径分隔符 */
        char c = name[i];
        if (i >= MAX_NAME_LEN ||  /* 为末尾的零字符预留空间 */
            !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return true;
}

/* Windows 设备名限制只适用于实际文件或目录。 */
static bool validDatabaseName(const char* name) {
    return validIdentifier(name) && !reservedName(name);
}

/* 根目录已存在时必须确实是文件夹；不存在时尝试创建一级目录。
 * 自定义路径的父目录应事先存在。所有系统调用都检查返回值。 */
static Result ensureDataRoot(void) {
    struct _stat info;  /* 查询成功后才可读取文件类型 */
    if (g_rootError[0] != '\0') {  /* 初始化失败时禁止向旧路径写入 */
        return makeError("%s", g_rootError);
    }
    if (_stat(g_dataRoot, &info) == 0) {  /* 成功说明路径存在，仍需确认类型 */
        if ((info.st_mode & _S_IFMT) != _S_IFDIR) {  /* 掩码取出类型位，忽略权限位 */
            return makeError("数据根路径不是文件夹");
        }
        return makeOk("");
    }
    if (errno != ENOENT) {  /* 只有路径不存在时才可以建目录 */
        return makeError("无法检查数据目录：%s", strerror(errno));
    }
    if (_mkdir(g_dataRoot) != 0) {  /* 父目录缺失时会返回错误 */
        return makeError("无法创建数据目录：%s", strerror(errno));
    }
    return makeOk("");
}

/* 共用检查：名称合法、根目录可用、拼接后的路径没有被截断。 */
static Result databasePath(const char* name, char* path, size_t capacity) {
    Result result;
    int length;  /* 保存所需字符数，不含结束符 */
    if (!validDatabaseName(name)) {
        return makeError("库名须为 1~%d 个英文字母、数字或下划线，且不能为设备名", MAX_NAME_LEN);
    }
    result = ensureDataRoot();  /* 即使启动后目录被移除，也会重新检查 */
    if (!result.ok) {
        return result;
    }
    length = snprintf(path, capacity, "%s/%s", g_dataRoot, name);  /* 默认根目录下的 school 库对应 data/school。 */
    if (length < 0 || (size_t)length >= capacity) {  /* 等于容量时已没有结束符的位置 */
        return makeError("数据库路径过长");
    }
    return makeOk("");
}

/* 确认是普通目录，拒绝符号链接或目录联接，避免操作到库目录之外。 */
static bool ordinaryDirectory(const char* path) {
    DWORD attr = GetFileAttributesA(path);  /* 同时获取目录标志与重解析点标志 */
    return attr != INVALID_FILE_ATTRIBUTES &&
        (attr & FILE_ATTRIBUTE_DIRECTORY) && !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

/* 遍历一个数据库。strict 为真时拒绝非表文件和子目录。
 * 删除分两轮：先检查所有内容，再执行删除，避免因杂项文件而误删一部分表。
 * 操作系统在第二轮发生 I/O 错误时仍可能部分完成，调用者会收到明确错误。 */
static Result scanTables(const char* dir, bool strict, bool erase, int* count) {
    WIN32_FIND_DATAA entry;  /* 保存本次匹配的文件名及属性 */
    HANDLE search;  /* 目录搜索句柄由 FindFirstFileA 返回，遍历结束用 FindClose 释放。 */
    char pattern[512], path[512];  /* 通配模式与实际要删除的路径分开 */
    int length;
    DWORD error;
    *count = 0;  /* 每轮扫描独立计数 */
    length = snprintf(pattern, sizeof(pattern), "%s/*", dir);  /* 扫描全部项目才能发现非表文件 */
    if (length < 0 || (size_t)length >= sizeof(pattern)) return makeError("路径过长");
    search = FindFirstFileA(pattern, &entry);
    if (search == INVALID_HANDLE_VALUE) {
        error = GetLastError();  /* 后续系统调用可能改写错误码 */
        if (error == ERROR_FILE_NOT_FOUND) return makeOk("");  /* 空目录允许删除 */
        return makeError("无法遍历数据库，系统错误 %lu", (unsigned long)error);
    }
    do {  /* FindFirstFileA 已返回第一项，先处理它再查找下一项。 */
        size_t n;
        bool tableFile;
        if (strcmp(entry.cFileName, ".") == 0 || strcmp(entry.cFileName, "..") == 0) continue;  /* 排除当前目录和父目录 */
        n = strlen(entry.cFileName);
        tableFile = n > 4 && equalsIgnoreCase(entry.cFileName + n - 4, ".tbl") &&  /* 先验证长度再计算扩展名位置 */
            !(entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
        if (!tableFile) {
            if (strict) {  /* 删库遇到陌生内容时停止 */
                FindClose(search);
                return makeError("数据库中有非表文件或子目录，请先检查");
            }
            continue;  /* 建表计数时跳过无关文件 */
        }
        (*count)++;  /* 只统计普通表文件 */
        if (erase) {  /* 预检阶段禁止修改磁盘 */
            length = snprintf(path, sizeof(path), "%s/%s", dir, entry.cFileName);
            if (length < 0 || (size_t)length >= sizeof(path) || remove(path) != 0) {
                FindClose(search);
                return makeError("删除表文件失败，数据库可能已部分删除");
            }
        }
    } while (FindNextFileA(search, &entry));
    error = GetLastError();  /* 区分遍历结束和中途失败 */
    FindClose(search);  /* 在返回结果前关闭句柄 */
    if (error != ERROR_NO_MORE_FILES) return makeError("遍历数据库失败");
    return makeOk("");
}

/* 所有表操作先检查选库状态和名称，再获得当前库及表的路径。 */
static Result tablePath(const char* name, char* path, size_t capacity, char* dir) {
    Result result;
    int length;
    if (g_currentDb[0] == '\0') return makeError("请先选择数据库");  /* 空串代表未选库 */
    if (!validDatabaseName(name)) return makeError("表名不合法");
    result = databasePath(g_currentDb, dir, 512);
    if (!result.ok) return result;
    if (!ordinaryDirectory(dir)) return makeError("当前数据库不存在或不是普通目录");  /* 选库后目录仍可能被外部移动 */
    length = snprintf(path, capacity, "%s/%s.tbl", dir, name);  /* 扩展名由存储层统一添加 */
    if (length < 0 || (size_t)length >= capacity) return makeError("表路径过长");
    return makeOk("");
}

/* 文件中的 int32 明确按小端序编码，不依赖结构体布局或主机字节序。 */
static void putHeaderInt(unsigned char* target, unsigned int value) {
    int i;
    for (i = 0; i < 4; i++) target[i] = (unsigned char)((value >> (8 * i)) & 255u);  /* 低位字节写在较小的地址 */
}

void setDataRoot(const char* dir) {
    Result result;
    /* 无效输入不改变当前目录；正常设置后必须重新选择数据库。 */
    if (dir == NULL || dir[0] == '\0') {
        return;
    }
    g_currentDb[0] = '\0';  /* 旧库名不能沿用到新目录 */
    g_rootError[0] = '\0';  /* 新一次设置允许从初始化错误中恢复 */
    /* 先检查长度，避免截断后误操作另一个目录。 */
    if (strlen(dir) >= sizeof(g_dataRoot)) {  /* 容量包含字符串结束符 */
        copyString(g_rootError, sizeof(g_rootError), "数据根目录路径过长");
        fprintf(stderr, "%s\n", g_rootError);  /* setDataRoot 无返回值，立即打印错误并保留原因供后续操作查询。 */
        return;
    }
    copyString(g_dataRoot, sizeof(g_dataRoot), dir);
    result = ensureDataRoot();
    if (!result.ok) {
        copyString(g_rootError, sizeof(g_rootError), result.message);  /* 保存原因供下次库操作查询 */
        fprintf(stderr, "%s\n", g_rootError);
    }
}

Result createDatabase(const char* dbName) {
    char path[512];  /* 预留根目录、分隔符和库名的空间 */
    struct _stat info;
    Result result = databasePath(dbName, path, sizeof(path));
    if (!result.ok) {
        return result;
    }
    /* 同名文件也不能覆盖；创建数据库本身不会自动选中它。 */
    if (_stat(path, &info) == 0) {
        return makeError("数据库或同名路径 %s 已存在", dbName);
    }
    if (errno != ENOENT) {  /* 权限不足不能当作路径不存在 */
        return makeError("无法检查数据库路径：%s", strerror(errno));
    }
    if (_mkdir(path) != 0) {  /* 建库不会改动当前选库状态 */
        return makeError("创建数据库失败：%s", strerror(errno));
    }
    return makeOk("已创建数据库 %s", dbName);
}

Result dropDatabase(const char* dbName) {
    char path[512];
    int count;
    Result result = databasePath(dbName, path, sizeof(path));
    if (!result.ok) return result;
    if (!ordinaryDirectory(path)) return makeError("数据库不存在或不是普通目录");
    result = scanTables(path, true, false, &count);  /* 预检时不移除任何文件 */
    if (!result.ok) return result;
    result = scanTables(path, true, true, &count);  /* 仅删除预检允许的表文件 */
    if (!result.ok) return result;
    if (_rmdir(path) != 0) return makeError("删除数据库目录失败：%s", strerror(errno));  /* 目录清空后才能移除 */
    /* Windows 路径不区分大小写，名称比较也应保持一致。 */
    if (equalsIgnoreCase(dbName, g_currentDb)) g_currentDb[0] = '\0';
    return makeOk("已删除数据库 %s", dbName);
}

Result useDatabase(const char* dbName) {
    char path[512];
    struct _stat info;
    Result result = databasePath(dbName, path, sizeof(path));
    if (!result.ok) {
        return result;
    }
    /* 先确认目录存在，失败时保持原来的选库状态。 */
    if (_stat(path, &info) != 0) {  /* 选择失败时不清空上一次选择 */
        return makeError("无法访问数据库 %s：%s", dbName, strerror(errno));
    }
    if ((info.st_mode & _S_IFMT) != _S_IFDIR) {
        return makeError("数据库路径 %s 不是文件夹", dbName);
    }
    if (!ordinaryDirectory(path)) return makeError("不允许选择链接目录");
    if (!copyString(g_currentDb, sizeof(g_currentDb), dbName)) {  /* 校验全部通过后再提交新状态 */
        return makeError("数据库名称过长");
    }
    return makeOk("已选择数据库 %s", dbName);
}

const char* currentDatabase(void) {
    return g_currentDb;  /* 返回内部只读字符串，调用者无需释放 */
}

Result createTable(const char* tableName, const Column columns[], int columnCount) {
    char path[512], dir[512];  /* 建表计数需要单独的目录路径 */
    unsigned char header[TABLE_HEADER_SIZE] = {0};  /* 空表没有记录区 */
    HANDLE file;
    DWORD written;  /* 通过实际写入量发现短写 */
    int i, j, count;
    Result result;
    /* 先验证字段数组及数量，再读取其中的元素。 */
    if (columns == NULL || columnCount < 1 || columnCount > MAX_COLUMNS)
        return makeError("字段数量必须为 1~%d，字段数组不能为空", MAX_COLUMNS);
    for (i = 0; i < columnCount; i++) {
        /* 字段名是定长数组，先确认数组范围内有结束符。 */
        if (memchr(columns[i].name, '\0', sizeof(columns[i].name)) == NULL ||
            !validIdentifier(columns[i].name)) return makeError("字段名不合法");
        if (columns[i].type != TYPE_INT && columns[i].type != TYPE_FLOAT &&
            columns[i].type != TYPE_STRING) return makeError("字段类型不合法");
        for (j = 0; j < i; j++)  /* 只比较前面已校验的字段 */
            if (equalsIgnoreCase(columns[i].name, columns[j].name)) return makeError("字段名重复");
    }
    result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return result;
    result = scanTables(dir, false, false, &count);  /* 每次从磁盘统计，避免缓存失效 */
    if (!result.ok) return result;
    if (count >= MAX_TABLES) return makeError("每个数据库最多 %d 张表", MAX_TABLES);
    /* 先在内存构造完整文件头；未使用的槽位已经全部清零。 */
    memcpy(header, TABLE_MAGIC, 4);  /* 文件标识仅占四字节 */
    putHeaderInt(header + 4, TABLE_VERSION);  /* 文件格式版本独立于软件版本 */
    putHeaderInt(header + 8, (unsigned int)columnCount);  /* 字段数决定有效槽位个数 */
    putHeaderInt(header + 12, 0);  /* 新表记录数从零开始 */
    for (i = 0; i < columnCount; i++) {
        unsigned char* slot = header + 16 + i * COLUMN_SLOT_SIZE;  /* 跳过前四个整数大小的固定区域 */
        copyString((char*)slot, COLUMN_NAME_SIZE, columns[i].name);  /* 每个名字占固定长度 */
        putHeaderInt(slot + COLUMN_NAME_SIZE, (unsigned int)columns[i].type);  /* 类型紧跟字段名存放 */
    }
    /* CREATE_NEW 保证同名文件不会被覆盖，即使检查后别的进程创建了文件。 */
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return makeError("无法创建表（可能已存在），系统错误 %lu", (unsigned long)GetLastError());
    if (!WriteFile(file, header, sizeof(header), &written, NULL) || written != sizeof(header)) {
        CloseHandle(file);  /* 必须先关闭句柄再清理 */
        remove(path);  /* 避免留下无法加载的半张表 */
        return makeError("写入表文件头失败");
    }
    if (!CloseHandle(file)) return makeError("关闭表文件失败");
    return makeOk("已创建表 %s", tableName);
}

Result dropTable(const char* tableName) {
    char path[512], dir[512];
    DWORD attr;
    Result result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return result;
    attr = GetFileAttributesA(path);  /* 删除前重新检查目标类型 */
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return makeError("表不存在或不是普通文件");
    if (remove(path) != 0) return makeError("删除表失败：%s", strerror(errno));  /* 只移除指定的单个表文件 */
    return makeOk("已删除表 %s", tableName);
}

bool tableExists(const char* tableName) {
    char path[512], dir[512];
    DWORD attr;
    Result result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return false;  /* 布尔接口将非法路径视为不可用 */
    attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES &&
        !(attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

/* 文件头单独保存，追加时无需在内存里展开整张表。
 * Windows MinGW 的 int 和 double 分别是小端 4 和 8 字节。 */
_Static_assert(sizeof(int) == 4 && sizeof(double) == 8, "unsupported numeric format");
typedef struct {
    Column cols[MAX_COLUMNS];  /* 字段顺序决定磁盘记录顺序 */
    int fields, rows, width;  /* fields 为列数，rows 为记录数，width 为每条记录在文件中占用的字节数。 */
} Schema;

/* 读取前检查文件长度，防止损坏的计数导致越界或读到半条记录。 */
static bool readSchema(FILE* f, Schema* s) {
    unsigned char h[TABLE_HEADER_SIZE];
    int version, i, j;
    if (fread(h, 1, sizeof(h), f) != sizeof(h) || memcmp(h, TABLE_MAGIC, 4)) return false;  /* 短文件和错误魔数都不接受 */
    memcpy(&version, h + 4, 4);  /* 使用复制避免未对齐的指针转换 */
    memcpy(&s->fields, h + 8, 4);  /* 校验后才用于数组下标 */
    memcpy(&s->rows, h + 12, 4);  /* 有效记录不超过一千条 */
    if (version != TABLE_VERSION || s->fields < 1 || s->fields > MAX_COLUMNS ||
        s->rows < 0 || s->rows > MAX_RECORDS) return false;
    s->width = 0;  /* 按列类型累加实际宽度，不能用包含未使用列和填充字节的 sizeof(Record)。 */
    for (i = 0; i < s->fields; i++) {
        const unsigned char* slot = h + 16 + i * COLUMN_SLOT_SIZE;
        int type;
        /* 字段名必须在槽位内结束，不能读入后面的类型字节。 */
        if (!memchr(slot, 0, COLUMN_NAME_SIZE) || !validIdentifier((const char*)slot)) return false;
        copyString(s->cols[i].name, COLUMN_NAME_SIZE, (const char*)slot);
        for (j = 0; j < i; j++)  /* 损坏的表头也可能含有重复列名 */
            if (equalsIgnoreCase(s->cols[j].name, s->cols[i].name)) return false;
        memcpy(&type, slot + COLUMN_NAME_SIZE, 4);  /* 类型码位于槽位末四字节 */
        if (type != TYPE_INT && type != TYPE_FLOAT && type != TYPE_STRING) return false;
        s->cols[i].type = (ColumnType)type;
        s->width += type == TYPE_INT ? 4 : type == TYPE_FLOAT ? 8 : STRING_FIELD_SIZE;  /* 浮点列采用双精度 */
    }
    return fseek(f, 0, SEEK_END) == 0 && ftell(f) == TABLE_HEADER_SIZE + s->rows * s->width &&
           fseek(f, TABLE_HEADER_SIZE, SEEK_SET) == 0;  /* 成功时文件位置指向第一条记录 */
}

/* 只写每列实际使用的成员，不能直接写带有填充字节的 Record。 */
static bool writeRow(FILE* f, const Schema* s, const Record* row) {
    int i;
    for (i = 0; i < s->fields; i++) {
        const Value* v = &row->values[i];  /* 每个字段只读取与类型对应的成员 */
        if (v->type != s->cols[i].type) return false;  /* 禁止隐式转换造成错位 */
        if (v->type == TYPE_INT) {
            if (fwrite(&v->intVal, 4, 1, f) != 1) return false;
        } else if (v->type == TYPE_FLOAT) {
            if (fwrite(&v->floatVal, 8, 1, f) != 1) return false;
        } else {
            /* 写满一个固定长度的槽位，字符串末尾补零。 */
            char str[STRING_FIELD_SIZE] = {0};
            if (!memchr(v->strVal, 0, sizeof(v->strVal))) return false;  /* 防止从未终止的数组读出界 */
            copyString(str, sizeof(str), v->strVal);
            if (fwrite(str, sizeof(str), 1, f) != 1) return false;
        }
    }
    return true;
}

/* 读取时恢复每个值的类型，供执行层比较和排序。 */
Result loadTable(const char* tableName, Table* out) {
    char path[512], dir[512];
    Schema s;  /* 这里只保存表结构，不在栈上创建整张表 */
    FILE* f;
    int i, j;
    Result result;
    if (!out) return makeError("输出表为空");
    result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return result;
    if (!tableExists(tableName)) return makeError("表不存在");
    f = fopen(path, "rb");  /* 二进制模式避免换行转换 */
    if (!f) return makeError("无法打开表");
    if (!readSchema(f, &s)) {
        fclose(f);  /* 文件头错误也要释放文件 */
        return makeError("表文件头或长度错误");
    }
    /* 先清空记录数，完整读取成功后才公布实际条数。 */
    out->recordCount = 0;
    out->columnCount = s.fields;
    copyString(out->name, sizeof(out->name), tableName);
    for (j = 0; j < s.fields; j++) out->columns[j] = s.cols[j];  /* 空表仍要返回完整的列定义 */
    for (i = 0; i < s.rows; i++) {  /* 外层按记录顺序读取 */
        for (j = 0; j < s.fields; j++) {  /* 内层按表头的列顺序读取 */
            Value* v = &out->records[i].values[j];
            v->type = s.cols[j].type;  /* 文件内的类型只存储在表头 */
            if (v->type == TYPE_INT) {
                if (fread(&v->intVal, 4, 1, f) != 1) goto invalid;
            } else if (v->type == TYPE_FLOAT) {
                if (fread(&v->floatVal, 8, 1, f) != 1) goto invalid;
            } else if (fread(v->strVal, STRING_FIELD_SIZE, 1, f) != 1 ||
                       !memchr(v->strVal, 0, STRING_FIELD_SIZE)) goto invalid;  /* 非法字符串不能交给上层打印 */
        }
    }
    if (fclose(f)) return makeError("关闭表失败");
    out->recordCount = s.rows;
    return makeOk("");
invalid:  /* 所有读记录失败的分支共用清理逻辑 */
    fclose(f);
    return makeError("记录损坏或读取失败");
}

/* 修改和删除只改变记录，保留原字段定义。先写临时文件，成功后再替换。 */
Result saveTable(const Table* table) {
    char path[512], dir[512], temp[512];  /* 临时路径不能覆盖原文件名 */
    unsigned char header[TABLE_HEADER_SIZE];
    Schema s;
    int i;
    FILE* f;
    bool ok;  /* 同时跟踪写入和关闭是否成功 */
    Result result;
    if (!table || !memchr(table->name, 0, sizeof(table->name)) ||
        table->recordCount < 0 || table->recordCount > MAX_RECORDS) return makeError("表参数错误");
    result = tablePath(table->name, path, sizeof(path), dir);
    if (!result.ok) return result;
    if (!tableExists(table->name)) return makeError("表不存在");
    f = fopen(path, "rb");
    if (!f) return makeError("无法读取原表");
    ok = readSchema(f, &s) && fseek(f, 0, SEEK_SET) == 0 &&  /* 校验通过后回到开头以保留字段定义 */
         fread(header, sizeof(header), 1, f) == 1;
    if (fclose(f) || !ok || s.fields != table->columnCount) return makeError("原表结构错误");
    for (i = 0; i < s.fields; i++) {  /* 拒绝通过保存记录改变表结构 */
        if (s.cols[i].type != table->columns[i].type ||
            strncmp(s.cols[i].name, table->columns[i].name, COLUMN_NAME_SIZE))
            return makeError("字段与原表不一致");
    }
    /* 临时文件放在同一个数据库目录，避免跨磁盘替换。 */
    if (!GetTempFileNameA(dir, "pdb", 0, temp)) return makeError("无法创建临时文件");
    f = fopen(temp, "wb");
    putHeaderInt(header + 12, (unsigned int)table->recordCount);  /* 删除记录后条数可能变小 */
    ok = f && fwrite(header, sizeof(header), 1, f) == 1;
    for (i = 0; ok && i < table->recordCount; i++) ok = writeRow(f, &s, &table->records[i]);  /* 任何一条失败都放弃替换 */
    if (f && fclose(f)) ok = false;  /* 缓冲写入错误可能在关闭时才报告 */
    if (!ok || !MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) {
        remove(temp);  /* 失败只清理临时文件 */
        return makeError("保存失败，请检查记录类型和文件权限");
    }
    return makeOk("");
}

/* 先追加完整记录，再更新偏移 12 的记录数。失败时尝试恢复原长度和计数。 */
Result appendRecord(const char* tableName, const Record* record) {
    char path[512], dir[512];
    Schema s;
    FILE* f;
    long end;  /* 保存写入前的长度供回滚使用 */
    int next;
    Result result;
    if (!record) return makeError("记录为空");
    result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return result;
    if (!tableExists(tableName)) return makeError("表不存在");
    f = fopen(path, "r+b");  /* 更新模式不会截断已有记录 */
    if (!f) return makeError("无法打开表");
    if (!readSchema(f, &s) || s.rows >= MAX_RECORDS) {
        fclose(f);
        return makeError("表格式错误或记录数已达上限");
    }
    end = TABLE_HEADER_SIZE + s.rows * s.width;  /* 原文件末尾就是下一条记录的起点 */
    next = s.rows + 1;
    if (fseek(f, end, SEEK_SET) || !writeRow(f, &s, record) || fflush(f) ||
        fseek(f, 12, SEEK_SET) || fwrite(&next, 4, 1, f) != 1 || fflush(f)) {  /* 偏移 12 处是记录数，整行写入并刷新后才更新它。 */
        bool restored;
        clearerr(f);  /* 清除错误标志后尝试恢复 */
        restored = fseek(f, 12, SEEK_SET) == 0 && fwrite(&s.rows, 4, 1, f) == 1 &&
                   fflush(f) == 0 && _chsize(_fileno(f), end) == 0;  /* 截去可能写入的半条记录 */
        fclose(f);
        return makeError(restored ? "追加失败，已恢复原表" : "追加失败，请检查表文件");
    }
    if (fclose(f)) return makeError("关闭表失败");
    return makeOk("");
}
