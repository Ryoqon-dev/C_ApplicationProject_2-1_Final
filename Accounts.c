#include "Common.h"
#include "Accounts.h"
#include "DataFile.h"
#include <bcrypt.h>
#include <sqlite3.h>

#define SALT_SIZE 16
#define HASH_SIZE 32
#define PASSWORD_ROUNDS 600000

static sqlite3* database;
static BCRYPT_ALG_HANDLE sha256;
static SRWLOCK databaseLock = SRWLOCK_INIT;

static int DerivePassword(const char* password, unsigned char salt[SALT_SIZE],
                          unsigned char hash[HASH_SIZE]) {
    return BCryptDeriveKeyPBKDF2(sha256, (PUCHAR)password, (ULONG)strlen(password),
        salt, SALT_SIZE, PASSWORD_ROUNDS, hash, HASH_SIZE, 0) == 0;
}

int OpenAccounts(const char* path) {
    int status = sqlite3_open_v2(path, &database,
        SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX, NULL);
    if (status == SQLITE_OK) status = sqlite3_busy_timeout(database, 3000);
    if (status == SQLITE_OK) {
        status = sqlite3_exec(database,
            "CREATE TABLE IF NOT EXISTS accounts ("
            "id TEXT PRIMARY KEY NOT NULL, salt BLOB NOT NULL, password_hash BLOB NOT NULL,"
            "age INTEGER NOT NULL, region TEXT NOT NULL)", NULL, NULL, NULL);
    }
    if (status != SQLITE_OK || BCryptOpenAlgorithmProvider(&sha256, BCRYPT_SHA256_ALGORITHM,
            NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG) != 0) {
        CloseAccounts();
        return -1;
    }
    return 0;
}

void CloseAccounts(void) {
    if (sha256) BCryptCloseAlgorithmProvider(sha256, 0);
    if (database) sqlite3_close(database);
    sha256 = NULL;
    database = NULL;
}

AccountResult RegisterAccount(const char* id, const char* password, int age, const char* region) {
    unsigned char salt[SALT_SIZE];
    unsigned char hash[HASH_SIZE];
    sqlite3_stmt* insert = NULL;
    int status = SQLITE_ERROR;
    AccountResult result = ACCOUNT_ERROR;

    if (BCryptGenRandom(NULL, salt, sizeof(salt), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0 ||
        !DerivePassword(password, salt, hash)) {
        SecureZeroMemory(hash, sizeof(hash));
        return ACCOUNT_ERROR;
    }

    // RETURNING 문이 커밋될 때까지 같은 연결의 다른 요청이 끼어들지 않도록 보호함
    AcquireSRWLockExclusive(&databaseLock);
    if (sqlite3_prepare_v2(database,
            "INSERT INTO accounts (id, salt, password_hash, age, region) VALUES (?, ?, ?, ?, ?) "
            "ON CONFLICT(id) DO NOTHING RETURNING id", -1, &insert, NULL) == SQLITE_OK &&
        sqlite3_bind_text(insert, 1, id, -1, SQLITE_STATIC) == SQLITE_OK &&
        sqlite3_bind_blob(insert, 2, salt, sizeof(salt), SQLITE_STATIC) == SQLITE_OK &&
        sqlite3_bind_blob(insert, 3, hash, sizeof(hash), SQLITE_STATIC) == SQLITE_OK &&
        sqlite3_bind_int(insert, 4, age) == SQLITE_OK &&
        sqlite3_bind_text(insert, 5, region, -1, SQLITE_STATIC) == SQLITE_OK) {
        status = sqlite3_step(insert);
        if (status == SQLITE_DONE) result = ACCOUNT_NO_MATCH;
        if (status == SQLITE_ROW && sqlite3_step(insert) == SQLITE_DONE) result = ACCOUNT_OK;
    }
    sqlite3_finalize(insert);
    ReleaseSRWLockExclusive(&databaseLock);
    SecureZeroMemory(hash, sizeof(hash));
    return result;
}

AccountResult AuthenticateAccount(const char* id, const char* password) {
    sqlite3_stmt* query = NULL;
    unsigned char salt[SALT_SIZE];
    unsigned char expected[HASH_SIZE];
    unsigned char actual[HASH_SIZE];
    AccountResult result = ACCOUNT_ERROR;
    unsigned int difference = 0;
    int i;

    AcquireSRWLockExclusive(&databaseLock);
    if (sqlite3_prepare_v2(database, "SELECT salt, password_hash FROM accounts WHERE id = ?",
                          -1, &query, NULL) == SQLITE_OK &&
        sqlite3_bind_text(query, 1, id, -1, SQLITE_STATIC) == SQLITE_OK) {
        int status = sqlite3_step(query);
        if (status == SQLITE_DONE) result = ACCOUNT_NO_MATCH;
        if (status == SQLITE_ROW && sqlite3_column_bytes(query, 0) == SALT_SIZE &&
            sqlite3_column_bytes(query, 1) == HASH_SIZE) {
            memcpy(salt, sqlite3_column_blob(query, 0), sizeof(salt));
            memcpy(expected, sqlite3_column_blob(query, 1), sizeof(expected));
            result = ACCOUNT_OK;
        }
    }
    sqlite3_finalize(query);
    ReleaseSRWLockExclusive(&databaseLock);
    if (result != ACCOUNT_OK) return result;

    if (!DerivePassword(password, salt, actual)) {
        SecureZeroMemory(actual, sizeof(actual));
        SecureZeroMemory(expected, sizeof(expected));
        return ACCOUNT_ERROR;
    }
    for (i = 0; i < HASH_SIZE; i++) difference |= expected[i] ^ actual[i];
    SecureZeroMemory(actual, sizeof(actual));
    SecureZeroMemory(expected, sizeof(expected));
    return difference ? ACCOUNT_NO_MATCH : ACCOUNT_OK;
}

int ImportLegacyAccounts(const char* path) {
    DataFile input;
    char line[BUF_SIZE];
    char* fields[4];
    int read;
    int count = 0;
    int age;

    if (OpenDataFile(&input, path) != 0) {
        fprintf(stderr, "[오류] 이전 계정 파일을 열 수 없습니다.\n");
        return -1;
    }
    if (sqlite3_exec(database, "BEGIN IMMEDIATE", NULL, NULL, NULL) != SQLITE_OK) {
        fclose(input.file);
        return -1;
    }

    while ((read = ReadUtf8Line(&input, line, sizeof(line))) > 0) {
        AccountResult result;
        if (!*line) continue;
        if (!SplitFields(line, fields, 4) || !*fields[0] || strlen(fields[0]) >= NAME_SIZE ||
            !*fields[1] || strlen(fields[1]) >= NAME_SIZE || strlen(fields[3]) >= REGION_SIZE ||
            !ParseInteger(fields[2], INT_MIN, INT_MAX, &age)) {
            read = DataFileError(&input, "이전 계정은 ID, 비밀번호, 나이, 지역의 탭 구분 형식이어야 합니다");
            break;
        }
        result = RegisterAccount(fields[0], fields[1], age, fields[3]);
        SecureZeroMemory(line, sizeof(line));
        if (result == ACCOUNT_ERROR) {
            read = DataFileError(&input, "계정 저장 실패");
            break;
        }
        if (result == ACCOUNT_OK) count++;
    }
    SecureZeroMemory(line, sizeof(line));
    fclose(input.file);
    if (read < 0 || sqlite3_exec(database, "COMMIT", NULL, NULL, NULL) != SQLITE_OK) {
        sqlite3_exec(database, "ROLLBACK", NULL, NULL, NULL);
        return -1;
    }
    printf("[완료] 이전 계정 %d개를 가져왔습니다.\n", count);
    return 0;
}
