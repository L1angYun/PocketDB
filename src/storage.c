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
 * 当前状态：已完成数据库和空表管理；记录读写待完成。
 */
#include "storage.h"

#include <stdio.h>
#include <direct.h>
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

/* 占位实现统一使用的提示，完成后删除 */
static Result notImplemented(const char* funcName) {
    return makeError("[存储层] %s 尚未实现", funcName);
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

Result loadTable(const char* tableName, Table* out) {
    (void)tableName;
    (void)out;
    /* TODO(A)：读文件头（校验魔数和版本）-> 读字段定义 -> 逐条逐字段读记录 */
    return notImplemented("loadTable");
}

Result saveTable(const Table* table) {
    (void)table;
    /* TODO(A)：以 "wb" 打开，重写文件头和全部记录 */
    return notImplemented("saveTable");
}

Result appendRecord(const char* tableName, const Record* record) {
    (void)tableName;
    (void)record;
    /* TODO(A)：以 "r+b" 打开 -> 读 recordCount -> fseek 到末尾写记录 -> 回写 recordCount+1 */
    return notImplemented("appendRecord");
}
