#ifndef DATA_FILE_H
#define DATA_FILE_H

#include <stdio.h>

typedef struct {
    FILE* file;
    const char* path;
    int lineNumber;
} DataFile;

int OpenDataFile(DataFile* input, const char* path);
int ReadUtf8Line(DataFile* input, char* line, int capacity);
int ReadCsvRow(DataFile* input, char* line, int capacity, char** fields, int maxFields);
int DataFileError(const DataFile* input, const char* message);

#endif
