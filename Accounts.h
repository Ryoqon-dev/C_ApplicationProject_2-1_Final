#ifndef ACCOUNTS_H
#define ACCOUNTS_H

typedef enum {
    ACCOUNT_ERROR = -1,
    ACCOUNT_NO_MATCH = 0,
    ACCOUNT_OK = 1
} AccountResult;

int OpenAccounts(const char* path);
void CloseAccounts(void);
int ImportLegacyAccounts(const char* path);
AccountResult RegisterAccount(const char* id, const char* password, int age, const char* region);
AccountResult AuthenticateAccount(const char* id, const char* password);

#endif
