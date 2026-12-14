/*
 * 文件名：storage.c
 * 模块  ：存储层（负责人：成员 A）
 * 功能  ：实现 storage.h 中声明的数据库目录管理和表文件读写。
 *
 * 实现提示：
 *   - 目录操作：<direct.h> 的 _mkdir / _rmdir；遍历目录用 <io.h> 的
 *     _findfirst / _findnext / _findclose；删除文件用 remove；
 *     判断文件或目录是否存在用 <io.h> 的 _access(path, 0) == 0。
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
static bool reservedName(const char* name) {
    size_t len = strlen(name);
    return equalsIgnoreCase(name, "con") || equalsIgnoreCase(name, "prn") ||
        equalsIgnoreCase(name, "aux") || equalsIgnoreCase(name, "nul") ||
        (len == 4 && name[3] >= '1' && name[3] <= '9' &&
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
static bool validDatabaseName(const char* name) {
    size_t i;
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    for (i = 0; name[i] != '\0'; i++) {
        char c = name[i];
        if (i >= MAX_NAME_LEN ||
            !((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
              (c >= '0' && c <= '9') || c == '_')) {
            return false;
        }
    }
    return !reservedName(name);
}

/* 根目录已存在时必须确实是文件夹；不存在时尝试创建一级目录。
 * 自定义路径的父目录应事先存在。所有系统调用都检查返回值。 */
static Result ensureDataRoot(void) {
    struct _stat info;
    if (g_rootError[0] != '\0') {
        return makeError("%s", g_rootError);
    }
    if (_stat(g_dataRoot, &info) == 0) {
        if ((info.st_mode & _S_IFMT) != _S_IFDIR) {
            return makeError("数据根路径不是文件夹");
        }
        return makeOk("");
    }
    if (errno != ENOENT) {
        return makeError("无法检查数据目录：%s", strerror(errno));
    }
    if (_mkdir(g_dataRoot) != 0) {
        return makeError("无法创建数据目录：%s", strerror(errno));
    }
    return makeOk("");
}

/* 共用检查：名称合法、根目录可用、拼接后的路径没有被截断。 */
static Result databasePath(const char* name, char* path, size_t capacity) {
    Result result;
    int length;
    if (!validDatabaseName(name)) {
        return makeError("库名须为 1~%d 个英文字母、数字或下划线", MAX_NAME_LEN);
    }
    result = ensureDataRoot();
    if (!result.ok) {
        return result;
    }
    length = snprintf(path, capacity, "%s/%s", g_dataRoot, name);
    if (length < 0 || (size_t)length >= capacity) {
        return makeError("数据库路径过长");
    }
    return makeOk("");
}

/* 确认是普通目录，拒绝符号链接或目录联接，避免操作到库目录之外。 */
static bool ordinaryDirectory(const char* path) {
    DWORD attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES &&
        (attr & FILE_ATTRIBUTE_DIRECTORY) && !(attr & FILE_ATTRIBUTE_REPARSE_POINT);
}

/* 遍历一个数据库。strict 为真时拒绝非表文件和子目录。
 * 删除分两轮：先检查所有内容，再执行删除，避免因杂项文件而误删一部分表。
 * 操作系统在第二轮发生 I/O 错误时仍可能部分完成，调用者会收到明确错误。 */
static Result scanTables(const char* dir, bool strict, bool erase, int* count) {
    WIN32_FIND_DATAA entry;
    HANDLE search;
    char pattern[512], path[512];
    int length;
    DWORD error;
    *count = 0;
    length = snprintf(pattern, sizeof(pattern), "%s/*", dir);
    if (length < 0 || (size_t)length >= sizeof(pattern)) return makeError("路径过长");
    search = FindFirstFileA(pattern, &entry);
    if (search == INVALID_HANDLE_VALUE) {
        error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) return makeOk("");
        return makeError("无法遍历数据库，系统错误 %lu", (unsigned long)error);
    }
    do {
        size_t n;
        bool tableFile;
        if (strcmp(entry.cFileName, ".") == 0 || strcmp(entry.cFileName, "..") == 0) continue;
        n = strlen(entry.cFileName);
        tableFile = n > 4 && equalsIgnoreCase(entry.cFileName + n - 4, ".tbl") &&
            !(entry.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
        if (!tableFile) {
            if (strict) {
                FindClose(search);
                return makeError("数据库中有非表文件或子目录，请先检查");
            }
            continue;
        }
        (*count)++;
        if (erase) {
            length = snprintf(path, sizeof(path), "%s/%s", dir, entry.cFileName);
            if (length < 0 || (size_t)length >= sizeof(path) || remove(path) != 0) {
                FindClose(search);
                return makeError("删除表文件失败，数据库可能已部分删除");
            }
        }
    } while (FindNextFileA(search, &entry));
    error = GetLastError();
    FindClose(search);
    if (error != ERROR_NO_MORE_FILES) return makeError("遍历数据库失败");
    return makeOk("");
}

/* 所有表操作先检查选库状态和名称，再获得当前库及表的路径。 */
static Result tablePath(const char* name, char* path, size_t capacity, char* dir) {
    Result result;
    int length;
    if (g_currentDb[0] == '\0') return makeError("请先选择数据库");
    if (!validDatabaseName(name)) return makeError("表名不合法");
    result = databasePath(g_currentDb, dir, 512);
    if (!result.ok) return result;
    if (!ordinaryDirectory(dir)) return makeError("当前数据库不存在或不是普通目录");
    length = snprintf(path, capacity, "%s/%s.tbl", dir, name);
    if (length < 0 || (size_t)length >= capacity) return makeError("表路径过长");
    return makeOk("");
}

/* 文件中的 int32 明确按小端序编码，不依赖结构体布局或主机字节序。 */
static void putHeaderInt(unsigned char* target, unsigned int value) {
    int i;
    for (i = 0; i < 4; i++) target[i] = (unsigned char)((value >> (8 * i)) & 255u);
}

void setDataRoot(const char* dir) {
    Result result;
    /* 无效输入不改变当前目录；正常设置后必须重新选择数据库。 */
    if (dir == NULL || dir[0] == '\0') {
        return;
    }
    g_currentDb[0] = '\0';
    g_rootError[0] = '\0';
    /* 先检查长度，避免截断后误操作另一个目录。 */
    if (strlen(dir) >= sizeof(g_dataRoot)) {
        copyString(g_rootError, sizeof(g_rootError), "数据根目录路径过长");
        fprintf(stderr, "%s\n", g_rootError);
        return;
    }
    copyString(g_dataRoot, sizeof(g_dataRoot), dir);
    result = ensureDataRoot();
    if (!result.ok) {
        copyString(g_rootError, sizeof(g_rootError), result.message);
        fprintf(stderr, "%s\n", g_rootError);
    }
}

Result createDatabase(const char* dbName) {
    char path[512];
    struct _stat info;
    Result result = databasePath(dbName, path, sizeof(path));
    if (!result.ok) {
        return result;
    }
    /* 同名文件也不能覆盖；创建数据库本身不会自动选中它。 */
    if (_stat(path, &info) == 0) {
        return makeError("数据库或同名路径 %s 已存在", dbName);
    }
    if (errno != ENOENT) {
        return makeError("无法检查数据库路径：%s", strerror(errno));
    }
    if (_mkdir(path) != 0) {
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
    result = scanTables(path, true, false, &count);
    if (!result.ok) return result;
    result = scanTables(path, true, true, &count);
    if (!result.ok) return result;
    if (_rmdir(path) != 0) return makeError("删除数据库目录失败：%s", strerror(errno));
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
    if (_stat(path, &info) != 0) {
        return makeError("无法访问数据库 %s：%s", dbName, strerror(errno));
    }
    if ((info.st_mode & _S_IFMT) != _S_IFDIR) {
        return makeError("数据库路径 %s 不是文件夹", dbName);
    }
    if (!copyString(g_currentDb, sizeof(g_currentDb), dbName)) {
        return makeError("数据库名称过长");
    }
    return makeOk("已选择数据库 %s", dbName);
}

const char* currentDatabase(void) {
    return g_currentDb;
}

Result createTable(const char* tableName, const Column columns[], int columnCount) {
    char path[512], dir[512];
    unsigned char header[TABLE_HEADER_SIZE] = {0};
    HANDLE file;
    DWORD written;
    int i, j, count;
    Result result;
    /* 先验证字段数组及数量，再读取其中的元素。 */
    if (columns == NULL || columnCount < 1 || columnCount > MAX_COLUMNS)
        return makeError("字段数量必须为 1~%d，字段数组不能为空", MAX_COLUMNS);
    for (i = 0; i < columnCount; i++) {
        /* 字段名是定长数组，先确认数组范围内有结束符。 */
        if (memchr(columns[i].name, '\0', sizeof(columns[i].name)) == NULL ||
            !validDatabaseName(columns[i].name)) return makeError("字段名不合法");
        if (columns[i].type != TYPE_INT && columns[i].type != TYPE_FLOAT &&
            columns[i].type != TYPE_STRING) return makeError("字段类型不合法");
        for (j = 0; j < i; j++)
            if (equalsIgnoreCase(columns[i].name, columns[j].name)) return makeError("字段名重复");
    }
    result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return result;
    result = scanTables(dir, false, false, &count);
    if (!result.ok) return result;
    if (count >= MAX_TABLES) return makeError("每个数据库最多 %d 张表", MAX_TABLES);
    /* 先在内存构造完整文件头；未使用的槽位已经全部清零。 */
    memcpy(header, TABLE_MAGIC, 4);
    putHeaderInt(header + 4, TABLE_VERSION);
    putHeaderInt(header + 8, (unsigned int)columnCount);
    putHeaderInt(header + 12, 0);
    for (i = 0; i < columnCount; i++) {
        unsigned char* slot = header + 16 + i * COLUMN_SLOT_SIZE;
        copyString((char*)slot, COLUMN_NAME_SIZE, columns[i].name);
        putHeaderInt(slot + COLUMN_NAME_SIZE, (unsigned int)columns[i].type);
    }
    /* CREATE_NEW 保证同名文件不会被覆盖，即使检查后别的进程创建了文件。 */
    file = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file == INVALID_HANDLE_VALUE)
        return makeError("无法创建表（可能已存在），系统错误 %lu", (unsigned long)GetLastError());
    if (!WriteFile(file, header, sizeof(header), &written, NULL) || written != sizeof(header)) {
        CloseHandle(file);
        remove(path);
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
    attr = GetFileAttributesA(path);
    if (attr == INVALID_FILE_ATTRIBUTES || (attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)))
        return makeError("表不存在或不是普通文件");
    if (remove(path) != 0) return makeError("删除表失败：%s", strerror(errno));
    return makeOk("已删除表 %s", tableName);
}

bool tableExists(const char* tableName) {
    char path[512], dir[512];
    DWORD attr;
    Result result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return false;
    attr = GetFileAttributesA(path);
    return attr != INVALID_FILE_ATTRIBUTES &&
        !(attr & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT));
}

/* 文件头单独保存，追加时无需在内存里展开整张表。
 * Windows MinGW 的 int 和 double 分别是小端 4 和 8 字节。 */
_Static_assert(sizeof(int) == 4 && sizeof(double) == 8, "unsupported numeric format");
typedef struct {
    Column cols[MAX_COLUMNS];
    int fields, rows, width;
} Schema;

/* 读取前检查文件长度，防止损坏的计数导致越界或读到半条记录。 */
static bool readSchema(FILE* f, Schema* s) {
    unsigned char h[TABLE_HEADER_SIZE];
    int version, i, j;
    if (fread(h, 1, sizeof(h), f) != sizeof(h) || memcmp(h, TABLE_MAGIC, 4)) return false;
    memcpy(&version, h + 4, 4);
    memcpy(&s->fields, h + 8, 4);
    memcpy(&s->rows, h + 12, 4);
    if (version != TABLE_VERSION || s->fields < 1 || s->fields > MAX_COLUMNS ||
        s->rows < 0 || s->rows > MAX_RECORDS) return false;
    s->width = 0;
    for (i = 0; i < s->fields; i++) {
        const unsigned char* slot = h + 16 + i * COLUMN_SLOT_SIZE;
        int type;
        /* 字段名必须在槽位内结束，不能读入后面的类型字节。 */
        if (!memchr(slot, 0, COLUMN_NAME_SIZE) || !validDatabaseName((const char*)slot)) return false;
        copyString(s->cols[i].name, COLUMN_NAME_SIZE, (const char*)slot);
        for (j = 0; j < i; j++)
            if (equalsIgnoreCase(s->cols[j].name, s->cols[i].name)) return false;
        memcpy(&type, slot + COLUMN_NAME_SIZE, 4);
        if (type != TYPE_INT && type != TYPE_FLOAT && type != TYPE_STRING) return false;
        s->cols[i].type = (ColumnType)type;
        s->width += type == TYPE_INT ? 4 : type == TYPE_FLOAT ? 8 : STRING_FIELD_SIZE;
    }
    return fseek(f, 0, SEEK_END) == 0 && ftell(f) == TABLE_HEADER_SIZE + s->rows * s->width &&
           fseek(f, TABLE_HEADER_SIZE, SEEK_SET) == 0;
}

/* 只写每列实际使用的成员，不能直接写带有填充字节的 Record。 */
static bool writeRow(FILE* f, const Schema* s, const Record* row) {
    int i;
    for (i = 0; i < s->fields; i++) {
        const Value* v = &row->values[i];
        if (v->type != s->cols[i].type) return false;
        if (v->type == TYPE_INT) {
            if (fwrite(&v->intVal, 4, 1, f) != 1) return false;
        } else if (v->type == TYPE_FLOAT) {
            if (fwrite(&v->floatVal, 8, 1, f) != 1) return false;
        } else {
            /* 写满一个固定长度的槽位，字符串末尾补零。 */
            char str[STRING_FIELD_SIZE] = {0};
            if (!memchr(v->strVal, 0, sizeof(v->strVal))) return false;
            copyString(str, sizeof(str), v->strVal);
            if (fwrite(str, sizeof(str), 1, f) != 1) return false;
        }
    }
    return true;
}

/* 读取时恢复每个值的类型，供执行层比较和排序。 */
Result loadTable(const char* tableName, Table* out) {
    char path[512], dir[512];
    Schema s;
    FILE* f;
    int i, j;
    Result result;
    if (!out) return makeError("输出表为空");
    result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return result;
    if (!tableExists(tableName)) return makeError("表不存在");
    f = fopen(path, "rb");
    if (!f) return makeError("无法打开表");
    if (!readSchema(f, &s)) {
        fclose(f);
        return makeError("表文件头或长度错误");
    }
    /* 先清空记录数，完整读取成功后才公布实际条数。 */
    out->recordCount = 0;
    out->columnCount = s.fields;
    copyString(out->name, sizeof(out->name), tableName);
    for (j = 0; j < s.fields; j++) out->columns[j] = s.cols[j];
    for (i = 0; i < s.rows; i++) {
        for (j = 0; j < s.fields; j++) {
            Value* v = &out->records[i].values[j];
            v->type = s.cols[j].type;
            if (v->type == TYPE_INT) {
                if (fread(&v->intVal, 4, 1, f) != 1) goto invalid;
            } else if (v->type == TYPE_FLOAT) {
                if (fread(&v->floatVal, 8, 1, f) != 1) goto invalid;
            } else if (fread(v->strVal, STRING_FIELD_SIZE, 1, f) != 1 ||
                       !memchr(v->strVal, 0, STRING_FIELD_SIZE)) goto invalid;
        }
    }
    if (fclose(f)) return makeError("关闭表失败");
    out->recordCount = s.rows;
    return makeOk("");
invalid:
    fclose(f);
    return makeError("记录损坏或读取失败");
}

/* 修改和删除只改变记录，保留原字段定义。先写临时文件，成功后再替换。 */
Result saveTable(const Table* table) {
    char path[512], dir[512], temp[512];
    unsigned char header[TABLE_HEADER_SIZE];
    Schema s;
    int i;
    FILE* f;
    bool ok;
    Result result;
    if (!table || !memchr(table->name, 0, sizeof(table->name)) ||
        table->recordCount < 0 || table->recordCount > MAX_RECORDS) return makeError("表参数错误");
    result = tablePath(table->name, path, sizeof(path), dir);
    if (!result.ok) return result;
    if (!tableExists(table->name)) return makeError("表不存在");
    f = fopen(path, "rb");
    if (!f) return makeError("无法读取原表");
    ok = readSchema(f, &s) && fseek(f, 0, SEEK_SET) == 0 &&
         fread(header, sizeof(header), 1, f) == 1;
    if (fclose(f) || !ok || s.fields != table->columnCount) return makeError("原表结构错误");
    for (i = 0; i < s.fields; i++) {
        if (s.cols[i].type != table->columns[i].type ||
            strncmp(s.cols[i].name, table->columns[i].name, COLUMN_NAME_SIZE))
            return makeError("字段与原表不一致");
    }
    /* 临时文件放在同一个数据库目录，避免跨磁盘替换。 */
    if (!GetTempFileNameA(dir, "pdb", 0, temp)) return makeError("无法创建临时文件");
    f = fopen(temp, "wb");
    putHeaderInt(header + 12, (unsigned int)table->recordCount);
    ok = f && fwrite(header, sizeof(header), 1, f) == 1;
    for (i = 0; ok && i < table->recordCount; i++) ok = writeRow(f, &s, &table->records[i]);
    if (f && fclose(f)) ok = false;
    if (!ok || !MoveFileExA(temp, path, MOVEFILE_REPLACE_EXISTING)) {
        remove(temp);
        return makeError("保存失败，请检查记录类型和文件权限");
    }
    return makeOk("");
}

/* 先追加完整记录，再更新偏移 12 的记录数。失败时尝试恢复原长度和计数。 */
Result appendRecord(const char* tableName, const Record* record) {
    char path[512], dir[512];
    Schema s;
    FILE* f;
    long end;
    int next;
    Result result;
    if (!record) return makeError("记录为空");
    result = tablePath(tableName, path, sizeof(path), dir);
    if (!result.ok) return result;
    if (!tableExists(tableName)) return makeError("表不存在");
    f = fopen(path, "r+b");
    if (!f) return makeError("无法打开表");
    if (!readSchema(f, &s) || s.rows >= MAX_RECORDS) {
        fclose(f);
        return makeError("表格式错误或记录数已达上限");
    }
    end = TABLE_HEADER_SIZE + s.rows * s.width;
    next = s.rows + 1;
    if (fseek(f, end, SEEK_SET) || !writeRow(f, &s, record) || fflush(f) ||
        fseek(f, 12, SEEK_SET) || fwrite(&next, 4, 1, f) != 1 || fflush(f)) {
        bool restored;
        clearerr(f);
        restored = fseek(f, 12, SEEK_SET) == 0 && fwrite(&s.rows, 4, 1, f) == 1 &&
                   fflush(f) == 0 && _chsize(_fileno(f), end) == 0;
        fclose(f);
        return makeError(restored ? "追加失败，已恢复原表" : "追加失败，请检查表文件");
    }
    if (fclose(f)) return makeError("关闭表失败");
    return makeOk("");
}
