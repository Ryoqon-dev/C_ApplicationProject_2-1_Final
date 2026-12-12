#include "Common.h"
#include "DataFile.h"

int OpenDataFile(DataFile* input, const char* path) {
    input->path = path;
    input->lineNumber = 0;
    input->file = fopen(path, "rb");
    return input->file ? 0 : -1;
}

int DataFileError(const DataFile* input, const char* message) {
    fprintf(stderr, "[오류] %s 파일 %d번째 줄 - %s\n", input->path, input->lineNumber, message);
    return -1;
}

int ReadUtf8Line(DataFile* input, char* line, int capacity) {
    char raw[BIG_BUF_SIZE];
    wchar_t wide[BIG_BUF_SIZE];
    int count;
    size_t length;
    char* start = raw;

    if (!fgets(raw, sizeof(raw), input->file)) {
        return ferror(input->file) ? DataFileError(input, "읽기 실패") : 0;
    }
    input->lineNumber++;
    length = strlen(raw);
    if (length == sizeof(raw) - 1 && raw[length - 1] != '\n') {
        return DataFileError(input, "한 줄의 길이 제한 초과");
    }
    if (input->lineNumber == 1 && strncmp(raw, "\xEF\xBB\xBF", 3) == 0) start += 3;
    raw[strcspn(raw, "\r\n")] = '\0';

    count = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, start, -1, wide, BIG_BUF_SIZE);
    if (!count) count = MultiByteToWideChar(949, MB_ERR_INVALID_CHARS, start, -1, wide, BIG_BUF_SIZE);
    if (!count || !WideCharToMultiByte(CP_UTF8, 0, wide, count, line, capacity, NULL, NULL)) {
        return DataFileError(input, "UTF-8 또는 CP949로 읽을 수 없거나 줄이 너무 깁니다");
    }
    return 1;
}

int ReadCsvRow(DataFile* input, char* line, int capacity, char** fields, int maxFields) {
    char* read = line;
    char* write = line;
    int count = 0;
    int status = ReadUtf8Line(input, line, capacity);
    if (status <= 0) return status;

    for (;;) {
        char delimiter;
        if (count == maxFields) return DataFileError(input, "CSV 열 개수 초과");
        fields[count++] = write;

        if (*read == '"') {
            read++;
            for (;;) {
                if (*read == '\0') return DataFileError(input, "닫히지 않은 CSV 따옴표");
                if (*read == '"' && *++read != '"') break;
                *write++ = *read++;
            }
            if (*read && *read != ',') return DataFileError(input, "잘못된 CSV 필드 구분자");
        } else {
            while (*read && *read != ',') *write++ = *read++;
        }

        delimiter = *read++;
        while (write > fields[count - 1] && isspace((unsigned char)write[-1])) write--;
        *write++ = '\0';
        while (isspace((unsigned char)*fields[count - 1])) fields[count - 1]++;
        if (!delimiter) return count;
    }
}
