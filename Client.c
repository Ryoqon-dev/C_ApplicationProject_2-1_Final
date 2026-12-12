// 프로젝트명 : 당신의 지역은 괜찮아요? (Is it safe around where you LIVE?)
// 파일명 : Client.c
/*  설명  : 치안 통계 분석 서버에 접속하여 로그인, 회원가입, 지역 선택, 기능 요청, 
            결과 출력을 수행하는 클라이언트 프로그램 역할                         */
// 작성자 : 2023243047 박교범
// 작성일 : 2026-05-25 ~ 2026-06-15

#include "Common.h"

// [서버 연결 소켓] 클라이언트가 서버와 통신할 때 사용하는 TCP 소켓
static SOCKET gSock = INVALID_SOCKET;
// [로그인 상태값] 초기 메뉴와 메인 메뉴를 구분하기 위해 로그인 여부를 저장함
static int gLoggedIn = 0;

// [클라이언트 함수 선언] 화면 대기, 입력, 요청 전송, 지역 선택, 메뉴 처리를 미리 선언함
static void PauseScreen(void);
static int GetStringInput(char* buffer, int maxSize, const char* prompt, int hideInput);
static int GetIntInput(int* value, const char* prompt);
static int RequestAndShow(PacketType type, const char* payload, int pauseAfter);
static int RequestText(PacketType type, const char* payload, char* out, int outSize);
static int SelectProvince(void);
static int SelectCity(int provinceIndex);
static void ShowInitialMenu(void);
static void ShowMainMenu(void);

static void ExitClient(int status) {
    closesocket(gSock);
    WSACleanup();
    exit(status);
}

// [프로그램 시작 함수] 서버 접속을 준비하고 로그인 상태에 맞는 메뉴를 반복 실행하는 함수
int main(void) {
    WSADATA wsaData;
    SOCKADDR_IN servAdr;

    // [콘솔 인코딩 설정] 한글 입출력이 깨지지 않도록 UTF-8 코드페이지를 적용함
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        printf("[오류] 네트워크 초기화 실패\n");
        return 1;
    }

    gSock = socket(PF_INET, SOCK_STREAM, 0);
    if (gSock == INVALID_SOCKET) {
        printf("[오류] 소켓 생성 실패\n");
        WSACleanup();
        return 1;
    }

    memset(&servAdr, 0, sizeof(servAdr));
    servAdr.sin_family = AF_INET;
    servAdr.sin_addr.s_addr = inet_addr("127.0.0.1");
    servAdr.sin_port = htons(PORT);

    printf("치안 통계 분석 서버에 연결하는 중입니다...\n");
    if (connect(gSock, (SOCKADDR*)&servAdr, sizeof(servAdr)) == SOCKET_ERROR) {
        printf("\n[연결 실패] Server.exe를 먼저 실행했는지 확인하세요.\n");
        closesocket(gSock);
        WSACleanup();
        return 1;
    }

    while (1) {
        if (gLoggedIn) ShowMainMenu();
        else ShowInitialMenu();
    }
}

// [결과 화면 대기] 조회 결과가 바로 사라지지 않도록 엔터 입력을 기다리는 함수
static void PauseScreen(void) {
    char line[BUF_SIZE];
    GetStringInput(line, sizeof(line), "\n계속하려면 엔터를 누르세요... ", 0);
}

// Windows 콘솔에서는 유니코드로 읽고, 리디렉션 입력은 UTF-8로 처리함
static int GetStringInput(char* buffer, int maxSize, const char* prompt, int hideInput) {
    HANDLE console = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode;
    int length = -1;
    printf("%s", prompt);
    fflush(stdout);

    if (GetConsoleMode(console, &mode)) {
        wchar_t line[BUF_SIZE];
        DWORD read = 0;
        DWORD total = 0;
        BOOL success;
        int truncated = 0;

        if (hideInput) SetConsoleMode(console, mode & ~ENABLE_ECHO_INPUT);
        do {
            success = ReadConsoleW(console, line, BUF_SIZE - 1, &read, NULL);
            if (!success || !read) break;
            total += read;
            if (total >= BUF_SIZE - 1) truncated = 1;
        } while (line[read - 1] != L'\n');
        if (hideInput) {
            SetConsoleMode(console, mode);
            putchar('\n');
        }
        if (!success || !read || (read <= 3 && line[0] == L'\x1a')) ExitClient(0);
        if (!truncated) {
            while (read && (line[read - 1] == L'\n' || line[read - 1] == L'\r')) read--;
            line[read] = L'\0';
            length = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, line, -1,
                buffer, maxSize, NULL, NULL) - 1;
        }
        if (hideInput) SecureZeroMemory(line, sizeof(line));
    } else {
        char line[BUF_SIZE];
        size_t size;
        if (!fgets(line, sizeof(line), stdin)) ExitClient(0);
        size = strcspn(line, "\r\n");
        if (size == sizeof(line) - 1) {
            int ch;
            while ((ch = getchar()) != '\n' && ch != EOF) { }
        } else if (size < (size_t)maxSize) {
            line[size] = '\0';
            memcpy(buffer, line, size + 1);
            length = (int)size;
        }
        if (hideInput) SecureZeroMemory(line, sizeof(line));
    }
    if (length < 0) {
        buffer[0] = '\0';
        printf("[입력 오류] 입력은 %d바이트까지 가능합니다.\n", maxSize - 1);
    }
    return length;
}

// [숫자 입력 함수] 메뉴 번호와 지역 번호처럼 정수 선택값을 입력받는 함수
static int GetIntInput(int* value, const char* prompt) {
    char buf[32];
    if (GetStringInput(buf, sizeof(buf), prompt, 0) < 0) return 0;
    if (ParseInteger(buf, 0, INT_MAX, value)) return 1;
    printf("[입력 오류] 숫자를 입력하세요.\n");
    return 0;
}

static PacketType Request(PacketType type, const char* payload, char* out, int outSize) {
    PacketHeader hdr;
    if (SendPacket(gSock, type, payload) != 0 || RecvPacket(gSock, &hdr, out, outSize) != 0) {
        printf("\n[오류] 서버와의 연결이 끊어졌습니다.\n");
        ExitClient(1);
    }
    return hdr.type;
}

static int RequestText(PacketType type, const char* payload, char* out, int outSize) {
    return Request(type, payload, out, outSize) == PKT_RES_TEXT ? 0 : -1;
}

// [기능 실행 함수] 로그인과 통계 조회 요청을 서버에 보내고 결과 문장을 화면에 출력하는 함수
static int RequestAndShow(PacketType type, const char* payload, int pauseAfter) {
    char res[BIG_BUF_SIZE];
    PacketType response = Request(type, payload, res, sizeof(res));

    if (response == PKT_LOGIN_RES) {
        if (res[0] == '1') {
            gLoggedIn = 1;
            printf("\n[성공] 로그인되었습니다.\n");
        } else {
            printf("\n[실패] 아이디 또는 비밀번호가 올바르지 않습니다.\n");
        }
    } else if (response == PKT_RES_TEXT || response == PKT_ERROR_RES) {
        printf("\n%s\n", res);
    } else {
        printf("\n[안내] 알 수 없는 서버 응답을 받았습니다.\n");
    }

    if (pauseAfter) PauseScreen();
    return response == PKT_ERROR_RES ? -1 : 0;
}

// [도시 선택 화면] 서버에서 도/시 목록을 받아 보여주고 선택 번호를 반환하는 함수
static int SelectProvince(void) {
    char list[BIG_BUF_SIZE];
    int provinceIndex = 0;

    putchar('\n');
    if (RequestText(PKT_REQ_PROVINCE_LIST, "", list, sizeof(list)) != 0) {
        printf("\n%s\n", list);
        PauseScreen();
        return 0;
    }
    printf("%s\n", list);
    if (!GetIntInput(&provinceIndex, "시·도 번호 선택 (0 = 돌아가기): ")) return 0;
    return provinceIndex;
}

// [시군구 선택 화면] 선택한 도/시에 포함된 하위 지역 목록을 받아 선택 번호를 반환하는 함수
static int SelectCity(int provinceIndex) {
    char payload[32];
    char list[BIG_BUF_SIZE];
    int cityIndex = 0;

    snprintf(payload, sizeof(payload), "%d", provinceIndex);
    putchar('\n');
    if (RequestText(PKT_REQ_CITY_LIST, payload, list, sizeof(list)) != 0) {
        printf("\n%s\n", list);
        PauseScreen();
        return 0;
    }
    printf("%s\n", list);
    if (!GetIntInput(&cityIndex, "시·군·구 번호 선택 (0 = 돌아가기): ")) return 0;
    return cityIndex;
}

// [인증 메뉴 처리] 로그인 전 화면에서 로그인, 회원가입, 종료 선택을 처리하는 함수
static void ShowInitialMenu(void) {
    int menu = 0;

    printf("\n==================================================\n");
    printf("      당신의 지역은 괜찮아요?\n");
    printf("      Is it safe around where you LIVE?\n");
    printf("==================================================\n");
    printf(" [1] 로그인\n");
    printf(" [2] 회원가입\n");
    printf(" [3] 종료\n");
    printf("==================================================\n");

    if (!GetIntInput(&menu, "메뉴 번호 선택: ")) return;

    if (menu == 1) {
        char id[NAME_SIZE] = {0};
        char pw[NAME_SIZE] = {0};
        char payload[BUF_SIZE];

        printf("\n[로그인]\n");
        if (GetStringInput(id, sizeof(id), "아이디: ", 0) <= 0 ||
            GetStringInput(pw, sizeof(pw), "비밀번호: ", 1) <= 0) {
            printf("[입력 오류] 아이디와 비밀번호를 입력하세요.\n");
            return;
        }
        snprintf(payload, sizeof(payload), "%s\t%s", id, pw);
        SecureZeroMemory(pw, sizeof(pw));
        RequestAndShow(PKT_LOGIN_REQ, payload, 0);
        SecureZeroMemory(payload, sizeof(payload));
        PauseScreen();
    } else if (menu == 2) {
        char id[NAME_SIZE] = {0};
        char pw[NAME_SIZE] = {0};
        char region[REGION_SIZE] = {0};
        int age = 0;
        char payload[BUF_SIZE];

        printf("\n[회원가입]\n");
        if (GetStringInput(id, sizeof(id), "사용자 ID: ", 0) <= 0 ||
            GetStringInput(pw, sizeof(pw), "사용자 비밀번호: ", 1) <= 0 ||
            !GetIntInput(&age, "나이: ") || age < 1 || age > 130 ||
            GetStringInput(region, sizeof(region), "거주 지역명 (예: 충남 아산시): ", 0) <= 0) {
            SecureZeroMemory(pw, sizeof(pw));
            printf("[입력 오류] 모든 항목을 입력하고 나이는 1~130으로 선택하세요.\n");
            return;
        }

        snprintf(payload, sizeof(payload), "%s\t%s\t%d\t%s", id, pw, age, region);
        SecureZeroMemory(pw, sizeof(pw));
        RequestAndShow(PKT_REGISTER_REQ, payload, 0);
        SecureZeroMemory(payload, sizeof(payload));
        PauseScreen();
    } else if (menu == 3) {
        printf("\n프로그램을 종료합니다.\n");
        ExitClient(0);
    } else {
        printf("\n잘못된 메뉴입니다.\n");
        PauseScreen();
    }
}

// [분석 메뉴 처리] 로그인 후 범죄 통계, 치안 인프라, 실질 위험도 기능을 실행하는 함수
static void ShowMainMenu(void) {
    int menu = 0;

    printf("\n==================================================\n");
    printf("        지역 치안 분석 메뉴\n");
    printf("==================================================\n");
    printf(" [1] 범죄 발생 통계 현황\n");
    printf(" [2] 치안 인프라 통계 현황\n");
    printf(" [3] 실질 치안 위험도와 맞춤형 가이드라인\n");
    printf(" [4] 로그아웃\n");
    printf(" [5] 지구대·파출소 찾기\n");
    printf("==================================================\n");

    if (!GetIntInput(&menu, "기능 번호 선택: ")) return;

    if (menu == 1) {
        int provinceIndex = SelectProvince();
        int cityIndex;
        char payload[64];
        if (provinceIndex <= 0) return;
        cityIndex = SelectCity(provinceIndex);
        if (cityIndex <= 0) return;
        snprintf(payload, sizeof(payload), "%d\t%d", provinceIndex, cityIndex);
        RequestAndShow(PKT_REQ_01_CRIME_TOP3, payload, 1);
    } else if (menu == 2) {
        int provinceIndex = SelectProvince();
        char payload[32];
        if (provinceIndex <= 0) return;
        snprintf(payload, sizeof(payload), "%d", provinceIndex);
        RequestAndShow(PKT_REQ_03_POLICE_COUNT, payload, 1);
    } else if (menu == 3) {
        int provinceIndex = SelectProvince();
        int cityIndex;
        char payload[64];
        if (provinceIndex <= 0) return;
        cityIndex = SelectCity(provinceIndex);
        if (cityIndex <= 0) return;
        snprintf(payload, sizeof(payload), "%d\t%d", provinceIndex, cityIndex);
        RequestAndShow(PKT_REQ_05_REAL_RISK, payload, 1);
    } else if (menu == 4) {
        if (RequestAndShow(PKT_LOGOUT_REQ, "", 1) == 0) gLoggedIn = 0;
    } else if (menu == 5) {
        int provinceIndex = SelectProvince();
        char keyword[REGION_SIZE];
        char payload[REGION_SIZE + 16];
        if (provinceIndex <= 0) return;
        if (GetStringInput(keyword, sizeof(keyword), "주소·관서명 검색어 (엔터 = 전체): ", 0) < 0) return;
        snprintf(payload, sizeof(payload), "%d\t%s", provinceIndex, keyword);
        RequestAndShow(PKT_REQ_STATION_LIST, payload, 1);
    } else {
        printf("\n잘못된 메뉴입니다.\n");
        PauseScreen();
    }
}
