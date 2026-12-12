// 프로젝트명 : 당신의 지역은 괜찮아요? (Is it safe around where you LIVE?)
// 파일명 : Server.c
/*  설명  : 클라이언트 요청을 받아 사용자 관리, CSV 데이터 로드, 통계 분석, 위험도 산출, 
            응답 전송을 수행하는 서버 프로그램 역할                                     */
// 작성자 : 2023243047 박교범
// 작성일 : 2026-05-25 ~ 2026-06-15

#include "Common.h"
#include "Accounts.h"
#include "DataFile.h"
#include <stdarg.h>

#define CRIME_FILE "data/CrimeStats.csv"
#define POLICE_FILE "data/PoliceStats.csv"
#define STATION_FILE "data/PoliceStations.csv"
#define MAX_STATIONS 4096
#define STATION_DISPLAY_LIMIT 12

// [지역 헤더 구조체] CrimeStats.csv의 지역명 헤더 한 칸을 저장하는 역할
typedef struct {
    char regionName[REGION_SIZE];     // 범죄 통계 CSV에 있는 지역명
} RegionHeader;

// [범죄 순위 항목] 특정 지역의 범죄 유형명과 발생 건수를 순위 계산용으로 저장함
typedef struct {
    char name[REGION_SIZE * 2 + 2]; // 두 범죄명과 그 사이 구분자
    int count;                      // 해당 범죄의 발생 건수
} CrimeRank;

// [범죄 최대 힙] 범죄 발생 건수가 큰 항목을 먼저 꺼내기 위한 자료구조 역할
typedef struct {
    CrimeRank items[MAX_CRIME_ROWS];    // 힙에 저장되는 범죄 순위 항목 배열
    int size;                           // 현재 힙에 저장된 항목 개수
} CrimeMaxHeap;

// [도시 매핑 정보] 메뉴 표시명, 공식 지역명, 범죄 CSV 접두어를 함께 보관함
typedef struct {
    char shortName[32];       // 클라이언트 메뉴에 출력할 짧은 지역명
    char officialName[64];    // 경찰 통계와 비교할 공식 지역명
    char crimePrefix[32];     // 범죄 통계 지역명과 비교할 접두어
} ProvinceInfo;

// [경찰 요약 정보] 선택한 도/시의 경찰관 수와 담당 인구 계산값을 저장함
typedef struct {
    char name[REGION_SIZE];     // 도/시 공식 지역명
    long long officerCount;     // 해당 도/시의 경찰관 수
    long long population;       // 해당 도/시의 담당 인구수
    double popPerOfficer;       // 경찰관 1인당 담당 인구수
} PoliceSummary;

typedef struct {
    int provinceIndex;
    char precinct[REGION_SIZE];
    char name[REGION_SIZE];
    char kind[16];
    char address[REGION_SIZE * 2];
} PoliceStation;

// [도시 매핑 배열] 클라이언트 메뉴 번호와 CSV 지역명을 연결해 주는 기준표 역할
static const ProvinceInfo gProvinces[] = {
    {"서울", "서울특별시", "서울"},
    {"부산", "부산광역시", "부산"},
    {"대구", "대구광역시", "대구"},
    {"인천", "인천광역시", "인천"},
    {"광주", "광주광역시", "광주"},
    {"대전", "대전광역시", "대전"},
    {"울산", "울산광역시", "울산"},
    {"세종", "세종특별자치시", "세종"},
    {"경기", "경기도", "경기도"},
    {"강원", "강원특별자치도", "강원도"},
    {"충북", "충청북도", "충북"},
    {"충남", "충청남도", "충남"},
    {"전북", "전북특별자치도", "전북"},
    {"전남", "전라남도", "전남"},
    {"경북", "경상북도", "경북"},
    {"경남", "경상남도", "경남"},
    {"제주", "제주특별자치도", "제주"}
};
#define PROVINCE_COUNT ((int)(sizeof(gProvinces) / sizeof(gProvinces[0])))

// [접속자 목록] 현재 서버에 연결된 클라이언트들을 연결 리스트로 저장함
static ClientNode* gClients = NULL;
static int gClientCount;
// [범죄 통계 목록] CrimeStats.csv의 범죄 유형별 통계 행을 연결 리스트로 저장함
static CrimeNode* gCrimes = NULL;
// [경찰 통계 목록] PoliceStats.csv의 지역별 경찰 인프라 정보를 연결 리스트로 저장함
static PoliceNode* gPolice = NULL;
// [범죄 지역 배열] 범죄 통계 CSV 헤더에 있는 지역명들을 순서대로 저장함
static RegionHeader gRegions[MAX_REGIONS];
// [범죄 지역 개수] CSV에서 실제로 읽어 온 지역 수를 저장함
static int gRegionCount = 0;
static int gDomesticRegionCount;
static PoliceStation gStations[MAX_STATIONS];
static int gStationCount;
// [공유 자원 잠금] 여러 스레드가 클라이언트 목록을 동시에 바꾸지 못하게 보호함
static HANDLE gMutex;
// [전국 범죄 평균] 지역별 총 범죄 발생 건수의 전국 평균값을 저장함
static double gNationalAvgCrime = 0.0;
// [전국 경찰 부담 평균] 경찰관 1인당 담당 인구수의 전국 평균값을 저장함
static double gNationalAvgPeoplePerOfficer = 0.0;

// [접속 처리 선언] 클라이언트 스레드 실행과 패킷 분기 처리를 미리 선언함
static unsigned WINAPI ClientHandler(void* arg);
static void HandleClientRequest(ClientNode* client, PacketHeader hdr, char* payload);
static void RemoveClient(ClientNode* client);
// [통계 준비 선언] CSV 적재, 전국 평균 계산, 데이터 검증을 미리 선언함
static int LoadStatistics(void);
static void CalculateAverages(void);
static int ValidateLoadedData(void);
// [순위 지역 선언] 범죄 순위 정렬과 지역 선택값 변환에 필요한 함수를 미리 선언함
static void SortCrimeRanks(CrimeRank* list, int count);
static void HeapPush(CrimeMaxHeap* heap, const CrimeRank* item);
static int HeapPop(CrimeMaxHeap* heap, CrimeRank* out);
static int RegionBelongsToProvince(int regionIndex, int provinceIndex);
static int ResolveRegionSelection(char* payload);
static int ResolveCityIndex(int provinceIndex, int cityNumber);
static long long GetRegionCrimeTotal(int regionIndex);
static int GetPoliceSummaryByProvince(int provinceIndex, PoliceSummary* out);
static int ProvinceIndexFromRegion(int regionIndex);
// [결과 문장 선언] 클라이언트에 보낼 목록, 통계, 위험도 안내 문장 생성을 미리 선언함
static void BuildProvinceList(char* out, int outSize);
static void BuildCityList(int provinceIndex, char* out, int outSize);
static void BuildCrimeAndSafety(int regionIndex, char* out, int outSize);
static void BuildPoliceAndResponse(int provinceIndex, char* out, int outSize);
static void BuildStationList(int provinceIndex, const char* keyword, char* out, int outSize);
static void BuildRiskAndGuide(int regionIndex, char* out, int outSize);
static const char* GetCrimeGuide(const char* crimeName);
static void AppendText(char* out, int outSize, int* used, const char* text);
static void AppendFormat(char* out, int outSize, int* used, const char* fmt, ...);
// [패킷 정리 선언] 정상/오류 응답 전송과 서버 메모리 해제를 미리 선언함
static void SendText(SOCKET sock, const char* text);
static void SendError(SOCKET sock, const char* text);
static void CleanupResources(void);

// [서버 시작 함수] 데이터 로드 후 서버 소켓을 열고 클라이언트 접속을 계속 받는 함수
int main(int argc, char** argv) {
    WSADATA wsaData;
    SOCKET servSock;
    SOCKADDR_IN servAdr;

    // [콘솔 인코딩 설정] 서버 콘솔에서 한글 로그가 깨지지 않도록 UTF-8을 적용함
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc != 1 && (argc != 3 || strcmp(argv[1], "--import-users") != 0)) {
        fprintf(stderr, "사용법: Server.exe [--import-users 파일경로]\n");
        return 1;
    }

    if (OpenAccounts("accounts.sqlite3") != 0) {
        fprintf(stderr, "[오류] accounts.sqlite3 또는 Windows 암호화 기능을 열 수 없습니다.\n");
        return 1;
    }
    if (argc == 3) {
        int result = ImportLegacyAccounts(argv[2]);
        CloseAccounts();
        return result != 0;
    }

    printf("==================================================\n");
    printf("      치안 통계 분석 서버를 시작합니다.\n");
    printf("==================================================\n");

    gMutex = CreateMutex(NULL, FALSE, NULL);
    if (!gMutex || LoadStatistics() != 0) {
        CleanupResources();
        return 1;
    }
    CalculateAverages();
    if (ValidateLoadedData() != 0) {
        printf("[오류] 통계 데이터 검증 실패. CSV 파일 내용을 확인하세요.\n");
        CleanupResources();
        return 1;
    }

    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        printf("[오류] WSAStartup 실패\n");
        CleanupResources();
        return 1;
    }

    servSock = socket(PF_INET, SOCK_STREAM, 0);
    if (servSock == INVALID_SOCKET) {
        printf("[오류] 서버 소켓 생성 실패\n");
        WSACleanup();
        CleanupResources();
        return 1;
    }

    memset(&servAdr, 0, sizeof(servAdr));
    servAdr.sin_family = AF_INET;
    servAdr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    servAdr.sin_port = htons(PORT);

    {
        int opt = 1;
        setsockopt(servSock, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char*)&opt, sizeof(opt));
    }

    if (bind(servSock, (SOCKADDR*)&servAdr, sizeof(servAdr)) == SOCKET_ERROR) {
        printf("[오류] 포트 %d 바인드 실패. 이미 실행 중인 서버가 있는지 확인하세요.\n", PORT);
        closesocket(servSock);
        WSACleanup();
        CleanupResources();
        return 1;
    }
    if (listen(servSock, 5) == SOCKET_ERROR) {
        printf("[오류] listen 실패\n");
        closesocket(servSock);
        WSACleanup();
        CleanupResources();
        return 1;
    }

    printf("[성공] 서버 준비 완료. 127.0.0.1:%d\n", PORT);
    printf("[정보] 국내 범죄 통계지역 %d개, 평균 범죄 %.1f건, 평균 담당 인구 %.1f명, 관서 %d곳\n",
        gDomesticRegionCount, gNationalAvgCrime, gNationalAvgPeoplePerOfficer, gStationCount);

    while (1) {
        SOCKADDR_IN clntAdr;
        int clntAdrSize = sizeof(clntAdr);
        SOCKET clntSock = accept(servSock, (SOCKADDR*)&clntAdr, &clntAdrSize);
        ClientNode* node;
        uintptr_t thread;

        if (clntSock == INVALID_SOCKET) continue;

        node = (ClientNode*)calloc(1, sizeof(ClientNode));
        if (!node) {
            closesocket(clntSock);
            continue;
        }

        node->sock = clntSock;
        WaitForSingleObject(gMutex, INFINITE);
        if (gClientCount >= MAX_CLIENTS) {
            ReleaseMutex(gMutex);
            closesocket(clntSock);
            free(node);
            continue;
        }
        node->next = gClients;
        gClients = node;
        gClientCount++;
        ReleaseMutex(gMutex);

        printf("[연결] 클라이언트 접속: %s\n", inet_ntoa(clntAdr.sin_addr));

        thread = _beginthreadex(NULL, 0, ClientHandler, node, 0, NULL);
        if (thread) CloseHandle((HANDLE)thread);
        else RemoveClient(node);
    }
}

// [클라이언트 스레드 루틴] 한 클라이언트의 패킷 수신과 연결 종료 정리를 맡는 함수
static unsigned WINAPI ClientHandler(void* arg) {
    ClientNode* client = arg;
    PacketHeader hdr;
    char payload[BIG_BUF_SIZE];

    while (RecvPacket(client->sock, &hdr, payload, sizeof(payload)) == 0) {
        HandleClientRequest(client, hdr, payload);
        if (hdr.type == PKT_LOGIN_REQ || hdr.type == PKT_REGISTER_REQ) {
            SecureZeroMemory(payload, sizeof(payload));
        }
    }
    RemoveClient(client);
    return 0;
}

static void RemoveClient(ClientNode* client) {
    ClientNode** link;
    WaitForSingleObject(gMutex, INFINITE);
    link = &gClients;
    while (*link && *link != client) link = &(*link)->next;
    if (*link) {
        *link = client->next;
        gClientCount--;
    }
    ReleaseMutex(gMutex);
    closesocket(client->sock);
    free(client);
}


static int LoadCrimeStatistics(DataFile* input) {
    char line[BIG_BUF_SIZE];
    char* fields[MAX_REGIONS + 2];
    int columns = ReadCsvRow(input, line, sizeof(line), fields, MAX_REGIONS + 2);
    int rowCount = 0;
    int count;
    int i;

    if (columns < 3 || strcmp(fields[0], "범죄대분류") != 0 || strcmp(fields[1], "범죄중분류") != 0) {
        return DataFileError(input, "범죄 통계 CSV 헤더가 올바르지 않습니다");
    }
    gRegionCount = columns - 2;
    for (i = 0; i < gRegionCount; i++) {
        const char* region = fields[i + 2];
        if (!*region || strlen(region) >= sizeof(gRegions[i].regionName)) {
            return DataFileError(input, "지역명이 비어 있거나 너무 깁니다");
        }
        strcpy(gRegions[i].regionName, region);
    }

    while ((count = ReadCsvRow(input, line, sizeof(line), fields, MAX_REGIONS + 2)) > 0) {
        CrimeNode* node;
        if (count != columns || rowCount >= MAX_CRIME_ROWS || !*fields[0] || !*fields[1] ||
            strlen(fields[0]) >= REGION_SIZE || strlen(fields[1]) >= REGION_SIZE) {
            return DataFileError(input, "범죄 유형 또는 지역 열 개수가 올바르지 않습니다");
        }
        node = calloc(1, sizeof(*node));
        if (!node) return DataFileError(input, "메모리를 할당할 수 없습니다");
        strcpy(node->majorType, fields[0]);
        strcpy(node->minorType, fields[1]);
        for (i = 0; i < gRegionCount; i++) {
            if (!ParseInteger(fields[i + 2], 0, INT_MAX, &node->counts[i])) {
                free(node);
                return DataFileError(input, "범죄 발생 건수는 0 이상의 정수여야 합니다");
            }
        }
        node->next = gCrimes;
        gCrimes = node;
        rowCount++;
    }
    return count < 0 ? -1 : 0;
}

static int LoadPoliceStatistics(DataFile* input) {
    char line[BIG_BUF_SIZE];
    char* fields[4];
    int count = ReadCsvRow(input, line, sizeof(line), fields, 4);
    if (count != 4 || strcmp(fields[0], "지방청") != 0 || strcmp(fields[1], "정 원") != 0 ||
        strcmp(fields[2], "인 구") != 0 || strcmp(fields[3], "1인당 담당인구") != 0) {
        return DataFileError(input, "경찰 인력 CSV 헤더가 올바르지 않습니다");
    }

    while ((count = ReadCsvRow(input, line, sizeof(line), fields, 4)) > 0) {
        PoliceNode row = {0};
        PoliceNode* node;
        if (count != 4 || !*fields[0] || strlen(fields[0]) >= sizeof(row.regionName)) {
            return DataFileError(input, "경찰 인력 통계 열을 확인하세요");
        }
        if ((strcmp(fields[0], "본 청") == 0 || strcmp(fields[0], "부속기관") == 0) &&
            !*fields[2] && !*fields[3]) continue;
        if (!ParseInteger(fields[1], 1, INT_MAX, &row.officerCount) ||
            !ParseInteger(fields[2], 1, INT_MAX, &row.population) ||
            !ParseInteger(fields[3], 1, INT_MAX, &row.popPerOfficer)) {
            return DataFileError(input, "경찰 정원과 관할 인구는 양의 정수여야 합니다");
        }
        node = malloc(sizeof(*node));
        if (!node) return DataFileError(input, "메모리를 할당할 수 없습니다");
        strcpy(row.regionName, fields[0]);
        row.next = gPolice;
        *node = row;
        gPolice = node;
    }
    return count < 0 ? -1 : 0;
}

static int FindStationProvince(const char* bureau) {
    int i;
    if (strcmp(bureau, "경기남부청") == 0 || strcmp(bureau, "경기북부청") == 0) return 9;
    for (i = 0; i < PROVINCE_COUNT; i++) {
        char name[64];
        snprintf(name, sizeof(name), "%.31s청", gProvinces[i].shortName);
        if (strcmp(name, bureau) == 0) return i + 1;
    }
    return 0;
}

static int LoadPoliceStations(DataFile* input) {
    char line[BIG_BUF_SIZE];
    char* fields[6];
    int count = ReadCsvRow(input, line, sizeof(line), fields, 6);
    if (count != 6 || strcmp(fields[1], "시도청") != 0 || strcmp(fields[2], "경찰서") != 0 ||
        strcmp(fields[3], "관서명") != 0 || strcmp(fields[4], "구분") != 0 || strcmp(fields[5], "주소") != 0) {
        return DataFileError(input, "지구대·파출소 CSV 헤더가 올바르지 않습니다");
    }

    while ((count = ReadCsvRow(input, line, sizeof(line), fields, 6)) > 0) {
        PoliceStation* station;
        if (count != 6 || gStationCount >= MAX_STATIONS) {
            return DataFileError(input, "지구대·파출소 CSV의 열 또는 행 개수를 확인하세요");
        }
        station = &gStations[gStationCount];
        station->provinceIndex = FindStationProvince(fields[1]);
        if (!station->provinceIndex || !*fields[2] || !*fields[3] || !*fields[5] ||
            strlen(fields[2]) >= sizeof(station->precinct) || strlen(fields[3]) >= sizeof(station->name) ||
            strlen(fields[5]) >= sizeof(station->address) ||
            (strcmp(fields[4], "지구대") != 0 && strcmp(fields[4], "파출소") != 0)) {
            return DataFileError(input, "지구대·파출소의 지역, 이름 또는 주소를 확인하세요");
        }
        strcpy(station->precinct, fields[2]);
        strcpy(station->name, fields[3]);
        strcpy(station->kind, fields[4]);
        strcpy(station->address, fields[5]);
        gStationCount++;
    }
    return count < 0 ? -1 : 0;
}

static int LoadStatistics(void) {
    const struct {
        const char* path;
        int (*load)(DataFile*);
    } sources[] = {
        {CRIME_FILE, LoadCrimeStatistics},
        {POLICE_FILE, LoadPoliceStatistics},
        {STATION_FILE, LoadPoliceStations}
    };
    size_t i;
    for (i = 0; i < sizeof(sources) / sizeof(sources[0]); i++) {
        DataFile input;
        int status;
        if (OpenDataFile(&input, sources[i].path) != 0) {
            fprintf(stderr, "[오류] %s 파일을 열 수 없습니다. 저장소 루트에서 실행하세요.\n", sources[i].path);
            return -1;
        }
        status = sources[i].load(&input);
        fclose(input.file);
        if (status != 0) return -1;
    }
    return 0;
}


// [초기 데이터 검증] 지역 매핑과 평균값이 정상적으로 준비됐는지 확인하는 함수
static int ValidateLoadedData(void) {
    int provinceIndex;
    CrimeNode* crime = gCrimes;
    PoliceNode* police = gPolice;

    if (gRegionCount <= 0 || gRegionCount > MAX_REGIONS) {
        printf("[검증 실패] 범죄 지역 개수가 올바르지 않습니다. regionCount=%d\n", gRegionCount);
        return -1;
    }
    if (!crime || !crime->next || !crime->next->next) {
        printf("[검증 실패] Top 3 산출에는 범죄 유형이 3개 이상 필요합니다.\n");
        return -1;
    }
    if (!police) {
        printf("[검증 실패] 경찰 통계 행이 없습니다.\n");
        return -1;
    }
    if (gNationalAvgCrime <= 0.0 || gNationalAvgPeoplePerOfficer <= 0.0) {
        printf("[검증 실패] 전국 평균 계산값이 올바르지 않습니다.\n");
        return -1;
    }

    for (provinceIndex = 1; provinceIndex <= PROVINCE_COUNT; provinceIndex++) {
        int foundCity = 0;
        int foundStation = 0;
        int i;
        PoliceSummary summary;

        for (i = 0; i < gRegionCount; i++) {
            if (RegionBelongsToProvince(i, provinceIndex)) {
                foundCity = 1;
                break;
            }
        }
        if (!foundCity) {
            printf("[검증 실패] %s에 해당하는 범죄 지역이 없습니다.\n", gProvinces[provinceIndex - 1].officialName);
            return -1;
        }
        if (!GetPoliceSummaryByProvince(provinceIndex, &summary)) {
            printf("[검증 실패] %s에 해당하는 경찰 통계가 없습니다.\n", gProvinces[provinceIndex - 1].officialName);
            return -1;
        }
        for (i = 0; i < gStationCount; i++) {
            if (gStations[i].provinceIndex == provinceIndex) {
                foundStation = 1;
                break;
            }
        }
        if (!foundStation) {
            printf("[검증 실패] %s에 해당하는 지구대·파출소가 없습니다.\n", gProvinces[provinceIndex - 1].officialName);
            return -1;
        }
    }

    printf("[검증] CSV 데이터와 지역 매핑 검증을 완료했습니다.\n");
    return 0;
}

// [전국 평균 계산] 범죄 발생 평균과 경찰관 1인당 담당 인구 평균을 계산하는 함수
static void CalculateAverages(void) {
    long long totalCrime = 0;
    long long totalPopulation = 0;
    long long totalOfficers = 0;
    int i;
    PoliceNode* p = gPolice;

    for (i = 0; i < gRegionCount; i++) {
        if (ProvinceIndexFromRegion(i) > 0) {
            totalCrime += GetRegionCrimeTotal(i);
            gDomesticRegionCount++;
        }
    }
    if (gDomesticRegionCount > 0) gNationalAvgCrime = (double)totalCrime / gDomesticRegionCount;

    while (p) {
        totalPopulation += p->population;
        totalOfficers += p->officerCount;
        p = p->next;
    }
    if (totalOfficers > 0) gNationalAvgPeoplePerOfficer = (double)totalPopulation / totalOfficers;
}

// [범죄 순위 교환] 힙 정렬 과정에서 두 범죄 순위 항목의 위치를 바꾸는 함수
static void SwapCrimeRank(CrimeRank* a, CrimeRank* b) {
    CrimeRank tmp = *a;
    *a = *b;
    *b = tmp;
}

// [범죄 순위 정렬] 최대 힙을 사용해 범죄 발생 건수 순서로 목록을 정렬하는 함수
static void SortCrimeRanks(CrimeRank* list, int count) {
    CrimeMaxHeap heap;
    CrimeRank item;
    int i;

    heap.size = 0;
    for (i = 0; i < count; i++) {
        HeapPush(&heap, &list[i]);
    }

    for (i = 0; i < count; i++) {
        if (HeapPop(&heap, &item)) list[i] = item;
    }
}

// [힙 삽입 함수] 새 범죄 순위 항목을 최대 힙의 올바른 위치에 넣는 함수
static void HeapPush(CrimeMaxHeap* heap, const CrimeRank* item) {
    int idx;
    if (!heap || !item || heap->size >= MAX_CRIME_ROWS) return;

    idx = heap->size++;
    heap->items[idx] = *item;

    while (idx > 0) {
        int parent = (idx - 1) / 2;
        if (heap->items[parent].count >= heap->items[idx].count) break;
        SwapCrimeRank(&heap->items[parent], &heap->items[idx]);
        idx = parent;
    }
}

// [힙 추출 함수] 최대 힙에서 발생 건수가 가장 큰 항목을 꺼내는 함수
static int HeapPop(CrimeMaxHeap* heap, CrimeRank* out) {
    int idx = 0;

    if (!heap || !out || heap->size <= 0) return 0;
    *out = heap->items[0];
    heap->items[0] = heap->items[--heap->size];

    while (1) {
        int left = idx * 2 + 1;
        int right = left + 1;
        int largest = idx;

        if (left < heap->size && heap->items[left].count > heap->items[largest].count) {
            largest = left;
        }
        if (right < heap->size && heap->items[right].count > heap->items[largest].count) {
            largest = right;
        }
        if (largest == idx) break;

        SwapCrimeRank(&heap->items[idx], &heap->items[largest]);
        idx = largest;
    }

    return 1;
}

// [도시 소속 판별] 범죄 통계 지역명이 선택한 도/시 범위에 포함되는지 확인하는 함수
static int RegionBelongsToProvince(int regionIndex, int provinceIndex) {
    const char* region;
    const char* prefix;
    if (regionIndex < 0 || regionIndex >= gRegionCount) return 0;
    if (provinceIndex < 1 || provinceIndex > PROVINCE_COUNT) return 0;
    region = gRegions[regionIndex].regionName;
    prefix = gProvinces[provinceIndex - 1].crimePrefix;
    return strncmp(region, prefix, strlen(prefix)) == 0;
}

// [시군구 번호 변환] 메뉴에서 고른 시/군/구 번호를 범죄 지역 배열 인덱스로 바꾸는 함수
static int ResolveCityIndex(int provinceIndex, int cityNumber) {
    int i;
    int count = 0;
    if (cityNumber <= 0) return -1;
    for (i = 0; i < gRegionCount; i++) {
        if (RegionBelongsToProvince(i, provinceIndex)) {
            count++;
            if (count == cityNumber) return i;
        }
    }
    return -1;
}

// [요청 지역 해석] 클라이언트 Payload에 들어 있는 도/시와 시/군/구 번호를 분석하는 함수
static int ResolveRegionSelection(char* payload) {
    char* fields[2];
    int province;
    int city;
    if (!SplitFields(payload, fields, 2) || !ParseInteger(fields[0], 1, PROVINCE_COUNT, &province) ||
        !ParseInteger(fields[1], 1, MAX_REGIONS, &city)) return -1;
    return ResolveCityIndex(province, city);
}

// [지역 범죄 합계] 선택한 지역에서 발생한 모든 범죄 건수를 더하는 함수
static long long GetRegionCrimeTotal(int regionIndex) {
    long long total = 0;
    CrimeNode* curr = gCrimes;
    while (curr) {
        total += curr->counts[regionIndex];
        curr = curr->next;
    }
    return total;
}

// [경찰 통계 요약] 선택한 도/시의 경찰관 수와 인구를 합산해 대응력 계산값을 만드는 함수
static int GetPoliceSummaryByProvince(int provinceIndex, PoliceSummary* out) {
    const ProvinceInfo* province;
    const char* sourceName;
    PoliceNode* curr;

    if (!out || provinceIndex < 1 || provinceIndex > PROVINCE_COUNT) return 0;
    province = &gProvinces[provinceIndex - 1];
    sourceName = province->officialName;
    if (provinceIndex == 8) sourceName = "세종자치시";
    if (provinceIndex == 10) sourceName = "강원도";
    if (provinceIndex == 13) sourceName = "전라북도";
    memset(out, 0, sizeof(*out));
    strcpy(out->name, province->officialName);

    curr = gPolice;
    while (curr) {
        int match = 0;
        if (provinceIndex == 9) {
            match = strcmp(curr->regionName, "경기도남부") == 0 || strcmp(curr->regionName, "경기도북부") == 0;
        } else {
            match = strcmp(curr->regionName, sourceName) == 0;
        }
        if (match) {
            out->officerCount += curr->officerCount;
            out->population += curr->population;
        }
        curr = curr->next;
    }

    if (out->officerCount <= 0) return 0;
    out->popPerOfficer = (double)out->population / out->officerCount;
    return 1;
}

// [상위 도시 찾기] 선택한 범죄 지역이 어느 도/시에 속하는지 인덱스로 찾는 함수
static int ProvinceIndexFromRegion(int regionIndex) {
    int i;
    for (i = 1; i <= PROVINCE_COUNT; i++) {
        if (RegionBelongsToProvince(regionIndex, i)) return i;
    }
    return -1;
}

// [도시 목록 생성] 클라이언트 메뉴에 출력할 도/시 선택 목록을 만드는 함수
static void BuildProvinceList(char* out, int outSize) {
    int i;
    int used = 0;
    used += snprintf(out + used, outSize - used,
        "도/시 단위 지역을 선택하세요.\n"
        "--------------------------------------------------\n");
    for (i = 0; i < PROVINCE_COUNT; i++) {
        used += snprintf(out + used, outSize - used, "%2d. %-6s (%s)\n",
            i + 1, gProvinces[i].shortName, gProvinces[i].officialName);
        if (used >= outSize) break;
    }
}

// [시군구 목록 생성] 선택한 도/시에 포함된 하위 지역 선택 목록을 만드는 함수
static void BuildCityList(int provinceIndex, char* out, int outSize) {
    int i;
    int count = 0;
    int used = 0;

    if (provinceIndex < 1 || provinceIndex > PROVINCE_COUNT) {
        snprintf(out, outSize, "잘못된 도/시 번호입니다.");
        return;
    }

    used += snprintf(out + used, outSize - used,
        "[%s] 시/군/구 지역을 선택하세요.\n"
        "--------------------------------------------------\n",
        gProvinces[provinceIndex - 1].officialName);

    for (i = 0; i < gRegionCount; i++) {
        if (RegionBelongsToProvince(i, provinceIndex)) {
            count++;
            used += snprintf(out + used, outSize - used, "%2d. %s\n", count, gRegions[i].regionName);
            if (used >= outSize) break;
        }
    }

    if (count == 0) snprintf(out, outSize, "해당 도/시에 표시할 시/군/구 데이터가 없습니다.");
}

// [문자열 추가 함수] 결과 버퍼에 일반 문장을 길이 초과 없이 이어 붙이는 함수
static void AppendText(char* out, int outSize, int* used, const char* text) {
    if (!out || !used || !text || *used >= outSize) return;
    *used += snprintf(out + *used, outSize - *used, "%s", text);
    if (*used >= outSize) *used = outSize - 1;
}

// [형식 문자열 추가] printf 형식의 문장을 결과 버퍼에 안전하게 이어 붙이는 함수
static void AppendFormat(char* out, int outSize, int* used, const char* fmt, ...) {
    va_list args;
    int written;

    if (!out || !used || !fmt || *used >= outSize) return;
    va_start(args, fmt);
    written = vsnprintf(out + *used, outSize - *used, fmt, args);
    va_end(args);

    if (written < 0) return;
    *used += written;
    if (*used >= outSize) *used = outSize - 1;
}

static int RankRegionCrimes(int regionIndex, CrimeRank* list) {
    const CrimeNode* crime = gCrimes;
    int count = 0;
    while (crime && count < MAX_CRIME_ROWS) {
        snprintf(list[count].name, sizeof(list[count].name), "%s - %s", crime->majorType, crime->minorType);
        list[count].count = crime->counts[regionIndex];
        count++;
        crime = crime->next;
    }
    SortCrimeRanks(list, count);
    return count;
}

// [범죄 통계 응답] 선택 지역의 범죄 현황, Top 3, 안전 등급 문장을 만드는 함수
static void BuildCrimeAndSafety(int regionIndex, char* out, int outSize) {
    CrimeRank list[MAX_CRIME_ROWS];
    int count = RankRegionCrimes(regionIndex, list);
    int used = 0;
    int i;
    long long total = GetRegionCrimeTotal(regionIndex);
    double ratio = gNationalAvgCrime > 0 ? (double)total / gNationalAvgCrime : 0.0;
    const char* grade = "안전";
    const char* comment = "국내 통계지역 평균의 0.70배 미만입니다.";

    if (ratio >= 1.20) {
        grade = "위험";
        comment = "국내 통계지역 평균의 1.20배 이상입니다.";
    } else if (ratio >= 0.70) {
        grade = "주의";
        comment = "국내 통계지역 평균의 0.70배 이상~1.20배 미만입니다.";
    }

    AppendFormat(out, outSize, &used,
        "\n[%s] 범죄 발생 통계 현황 (2025년)\n"
        "============================================================\n"
        "[요약]\n"
        "- 총 범죄 발생 건수 : %lld건\n"
        "- 국내 통계지역 평균: %.1f건\n"
        "- 평균 대비 비율    : %.2f배\n"
        "- 범죄 안전 등급    : %s\n"
        "- 해석              : %s\n\n"
        "[Top 3 범죄 유형]\n"
        "  1. %-28s %7d건\n"
        "  2. %-28s %7d건\n"
        "  3. %-28s %7d건\n"
        "------------------------------------------------------------\n"
        "[전체 범죄 유형별 발생 현황]\n"
        "순위 | 발생 건수 | 범죄 유형\n"
        "-----+-----------+--------------------------------\n",
        gRegions[regionIndex].regionName,
        total, gNationalAvgCrime, ratio, grade, comment,
        list[0].name, list[0].count,
        list[1].name, list[1].count,
        list[2].name, list[2].count);

    for (i = 0; i < count; i++) {
        AppendFormat(out, outSize, &used, "%4d | %7d건 | %s\n",
            i + 1, list[i].count, list[i].name);
        if (used >= outSize - 256) break;
    }

    AppendText(out, outSize, &used,
        "============================================================\n"
        "출처: 경찰청 범죄 발생 지역별 통계 (2025-12-31)\n"
        "등급은 인구를 보정하지 않은 발생 건수 기반의 프로젝트 참고 지표입니다.");
}

// [경찰 인프라 응답] 선택 도/시의 경찰관 수, 담당 인구, 대응력 판단 문장을 만드는 함수
static void BuildPoliceAndResponse(int provinceIndex, char* out, int outSize) {
    PoliceSummary police;
    double ratio;
    const char* status;

    if (!GetPoliceSummaryByProvince(provinceIndex, &police)) {
        snprintf(out, outSize, "해당 도/시의 경찰 통계를 찾을 수 없습니다.");
        return;
    }

    ratio = gNationalAvgPeoplePerOfficer > 0 ? (double)police.popPerOfficer / gNationalAvgPeoplePerOfficer : 0.0;
    status = police.popPerOfficer > gNationalAvgPeoplePerOfficer
        ? "평균보다 담당 인구가 많음"
        : "평균 이하의 담당 인구";

    snprintf(out, outSize,
        "\n[%s] 치안 인프라 통계 현황\n"
        "============================================================\n"
        "[요약]\n"
        "- 경찰 정원                 : %lld명\n"
        "- 관할 인구                 : %lld명\n"
        "- 경찰관 1인당 담당 인구수  : %.1f명\n"
        "- 전국 평균 담당 인구수     : %.1f명\n"
        "- 평균 대비 부담 비율       : %.2f배\n"
        "- 경찰 인프라 부담          : %s\n"
        "------------------------------------------------------------\n"
        "출처: 경찰청 전국 시도별 경찰관 1인당 담당 인구수 현황 (2020-05-07 자료)\n"
        "이 비율은 경찰 정원과 인구 기준이며 실제 출동시간을 측정하지 않습니다.",
        police.name, police.officerCount, police.population, police.popPerOfficer,
        gNationalAvgPeoplePerOfficer, ratio, status);
}

static void BuildStationList(int provinceIndex, const char* keyword, char* out, int outSize) {
    int i;
    int used = 0;
    int matches = 0;

    AppendFormat(out, outSize, &used, "[%s] 지구대·파출소 찾기\n검색어: %s\n\n",
        gProvinces[provinceIndex - 1].officialName, *keyword ? keyword : "전체");
    for (i = 0; i < gStationCount; i++) {
        const PoliceStation* station = &gStations[i];
        if (station->provinceIndex != provinceIndex ||
            (*keyword && !strstr(station->name, keyword) && !strstr(station->address, keyword) &&
             !strstr(station->precinct, keyword))) continue;
        if (++matches > STATION_DISPLAY_LIMIT) continue;
        AppendFormat(out, outSize, &used, "%2d. %s (%s, %s)\n    %s\n", matches,
            station->name, station->kind, station->precinct, station->address);
    }
    if (!matches) AppendText(out, outSize, &used, "검색 결과가 없습니다. 주소나 관서명의 일부로 다시 검색하세요.\n");
    AppendFormat(out, outSize, &used, "\n검색 결과 %d곳", matches);
    if (matches > STATION_DISPLAY_LIMIT) {
        AppendFormat(out, outSize, &used, " (공개 파일 순서로 처음 %d곳 표시)", STATION_DISPLAY_LIMIT);
    }
    AppendText(out, outSize, &used, "\n출처: 경찰청 전국 지구대 파출소 주소 현황 (2025-12-31)");
}

// [예방 가이드 선택] 대표 범죄 유형에 어울리는 생활 안전 수칙 문장을 고르는 함수
static const char* GetCrimeGuide(const char* crimeName) {
    if (!crimeName) return "기본 생활 안전수칙을 지키고 위험 상황은 112에 신고하세요.";

    if (strstr(crimeName, "사기")) {
        return "문자 링크, 택배/검찰/금융기관 사칭 전화, 계좌 이체 요구를 바로 믿지 말고 공식 앱이나 대표번호로 재확인하세요.";
    }
    if (strstr(crimeName, "절도")) {
        return "외출 전 현관과 창문 잠금 상태를 확인하고, 차량과 자전거 및 무인택배함에는 귀중품을 오래 두지 마세요.";
    }
    if (strstr(crimeName, "교통")) {
        return "출퇴근 시간대와 야간 보행 시 횡단보도와 이면도로를 특히 주의하고, 음주운전 의심 차량은 즉시 신고하세요.";
    }
    if (strstr(crimeName, "폭력") || strstr(crimeName, "폭행") || strstr(crimeName, "상해") ||
        strstr(crimeName, "협박") || strstr(crimeName, "손괴")) {
        return "심야 시간대 유흥가와 좁은 골목 통행을 줄이고, 시비 상황은 대응보다 거리 확보와 신고를 우선하세요.";
    }
    if (strstr(crimeName, "강간") || strstr(crimeName, "강제추행") || strstr(crimeName, "성풍속")) {
        return "늦은 시간 혼자 이동할 때 밝은 길을 이용하고, 불안한 상황에서는 위치 공유와 안전귀가 서비스를 활용하세요.";
    }
    if (strstr(crimeName, "강도") || strstr(crimeName, "살인") || strstr(crimeName, "방화") ||
        strstr(crimeName, "강력")) {
        return "위험 신호가 보이면 즉시 사람이 많은 곳으로 이동하고, 직접 제압보다 112 신고와 주변 도움 요청을 우선하세요.";
    }
    if (strstr(crimeName, "횡령") || strstr(crimeName, "배임") || strstr(crimeName, "특별경제")) {
        return "금전 거래와 계약은 증빙을 남기고, 개인 계좌 입금 요구나 비공식 투자 권유는 가족이나 기관과 재확인하세요.";
    }
    if (strstr(crimeName, "마약")) {
        return "출처가 불분명한 약물, 음료, 택배 수령을 거절하고, 관련 권유나 의심 장소는 가까운 경찰관서에 신고하세요.";
    }
    if (strstr(crimeName, "도박")) {
        return "불법 도박 사이트 링크와 고수익 보장 홍보를 차단하고, 청소년 또는 가족 피해가 의심되면 상담기관 도움을 받으세요.";
    }
    if (strstr(crimeName, "보건")) {
        return "불법 의약품, 무허가 시술, 가짜 건강식품 거래를 피하고, 의심 업체는 식약처 또는 관할 기관에 확인하세요.";
    }
    if (strstr(crimeName, "선거")) {
        return "금품 제공, 허위사실 유포, 개인정보를 요구하는 선거 연락은 선관위 안내와 공식 채널로 확인하세요.";
    }
    if (strstr(crimeName, "병역")) {
        return "병역 관련 서류와 개인정보는 공식 병무청 채널에서만 처리하고, 대리 처리와 금전 요구는 거절하세요.";
    }
    if (strstr(crimeName, "환경")) {
        return "폐기물 무단투기와 오염 행위 발견 시 위치와 시간을 기록해 지자체 또는 경찰에 신고하세요.";
    }
    if (strstr(crimeName, "기타")) {
        return "기타 범죄 비중이 높으므로 생활권 주변의 반복 민원과 위험 장소를 기록하고 지자체 또는 경찰 신고 채널을 활용하세요.";
    }
    if (strstr(crimeName, "지능")) {
        return "개인정보, 인증번호, 금융정보 요구에 응답하지 말고 의심 메시지는 삭제 전 캡처해 신고 자료로 보관하세요.";
    }

    return "주요 생활권의 조명, CCTV, 귀가 동선을 확인하고 위험 상황은 직접 해결하려 하지 말고 신고하세요.";
}

// [실질 위험도 응답] 범죄 위험도와 치안 부담을 함께 반영한 위험도 안내를 만드는 함수
static void BuildRiskAndGuide(int regionIndex, char* out, int outSize) {
    CrimeRank list[MAX_CRIME_ROWS];
    PoliceSummary police;
    int used = 0;
    int provinceIndex = ProvinceIndexFromRegion(regionIndex);
    long long total = GetRegionCrimeTotal(regionIndex);
    double crimeRatio = gNationalAvgCrime > 0 ? (double)total / gNationalAvgCrime : 0.0;
    double policeRatio;
    double risk;
    const char* label = "낮음";
    const char* comment = "프로젝트 결합 지수가 0.90 미만입니다.";
    const char* action = "기본 생활 안전수칙을 유지하고, 자주 이동하는 생활권의 위험 지점을 확인하세요.";

    RankRegionCrimes(regionIndex, list);

    if (!GetPoliceSummaryByProvince(provinceIndex, &police)) {
        snprintf(out, outSize, "해당 지역의 도/시 경찰 인프라 정보를 찾을 수 없습니다.");
        return;
    }

    policeRatio = gNationalAvgPeoplePerOfficer > 0 ? (double)police.popPerOfficer / gNationalAvgPeoplePerOfficer : 0.0;
    risk = crimeRatio * policeRatio;

    if (risk >= 1.40) {
        label = "높음";
        comment = "프로젝트 결합 지수가 1.40 이상입니다.";
        action = "야간 이동 동선을 짧고 밝은 길 위주로 조정하고, 반복적으로 불안한 장소는 112 또는 지자체 안전신문고에 기록 신고하세요.";
    } else if (risk >= 0.90) {
        label = "보통";
        comment = "프로젝트 결합 지수가 0.90 이상~1.40 미만입니다.";
        action = "주요 범죄 유형에 맞춰 개인 예방수칙을 강화하고, 귀가 시간과 이동 경로를 가족이나 지인과 공유하세요.";
    }

    AppendFormat(out, outSize, &used,
        "\n[%s] 실질 치안 위험도와 맞춤형 치안 가이드라인\n"
        "============================================================\n"
        "[위험도 요약]\n"
        "- 지역 총 범죄 발생 건수    : %lld건\n"
        "- 국내 통계지역 평균 건수   : %.1f건\n"
        "- 범죄 비율                 : %.2f배\n"
        "- 적용 경찰 인프라 지역     : %s\n"
        "- 경찰 인프라 부담 비율     : %.2f배\n"
        "- 실질 치안 위험도          : %.2f\n"
        "- 위험도 평가               : %s\n"
        "- 해석                      : %s\n"
        "------------------------------------------------------------\n"
        "[계산식]\n"
        "실질위험도 = 국내 통계지역 평균 대비 범죄 건수 비율 × 경찰 인프라 부담 비율\n"
        "2025년 범죄 건수에 상위 시·도의 경찰 인력 통계(2020-05-07 공개 자료)를 적용합니다.\n"
        "인구 보정이 없는 프로젝트 참고 지표로, 현재 위험이나 개인의 피해 확률을 예측할 수 없습니다.\n"
        "------------------------------------------------------------\n"
        "[우선 행동 안내]\n"
        "- %s\n"
        "------------------------------------------------------------\n"
        "[주요 범죄 유형별 맞춤 가이드]\n",
        gRegions[regionIndex].regionName, total, gNationalAvgCrime, crimeRatio,
        police.name, policeRatio, risk, label, comment, action);

    AppendFormat(out, outSize, &used,
        "1. %s (%d건)\n   - %s\n",
        list[0].name, list[0].count, GetCrimeGuide(list[0].name));
    AppendFormat(out, outSize, &used,
        "2. %s (%d건)\n   - %s\n",
        list[1].name, list[1].count, GetCrimeGuide(list[1].name));
    AppendFormat(out, outSize, &used,
        "3. %s (%d건)\n   - %s\n",
        list[2].name, list[2].count, GetCrimeGuide(list[2].name));

    AppendText(out, outSize, &used,
        "------------------------------------------------------------\n"
        "[공통 지침]\n"
        "- 위험 상황은 직접 해결하려 하지 말고 112에 신고하세요.\n"
        "- 반복적으로 불안한 장소는 시간, 위치, 상황을 기록해\n"
        "  경찰 또는 지자체 민원 채널에 전달하세요.");
}

// [정상 응답 송신] 분석 성공 결과를 PKT_RES_TEXT 패킷으로 보내는 함수
static void SendText(SOCKET sock, const char* text) {
    SendPacket(sock, PKT_RES_TEXT, text ? text : "");
}

// [오류 응답 송신] 잘못된 요청이나 처리 실패 내용을 PKT_ERROR_RES 패킷으로 보내는 함수
static void SendError(SOCKET sock, const char* text) {
    SendPacket(sock, PKT_ERROR_RES, text ? text : "");
}

// [패킷 요청 분기] 수신한 메시지 타입에 따라 로그인, 회원가입, 목록, 분석 기능을 나누어 실행하는 함수
static void HandleClientRequest(ClientNode* client, PacketHeader hdr, char* payload) {
    SOCKET sock = client->sock;
    char res[BIG_BUF_SIZE];
    int province;

    if (hdr.type == PKT_LOGIN_REQ) {
        AccountResult result = ACCOUNT_NO_MATCH;
        char* fields[2];
        client->id[0] = '\0';
        if (SplitFields(payload, fields, 2) && *fields[0] && *fields[1] &&
            strlen(fields[0]) < NAME_SIZE && strlen(fields[1]) < NAME_SIZE) {
            result = AuthenticateAccount(fields[0], fields[1]);
        }

        if (result == ACCOUNT_ERROR) {
            SendError(sock, "계정 정보를 읽을 수 없습니다.");
            return;
        }
        if (result == ACCOUNT_OK) strcpy(client->id, fields[0]);
        SendPacket(sock, PKT_LOGIN_RES, result == ACCOUNT_OK ? "1" : "0");
        return;
    }

    if (hdr.type == PKT_REGISTER_REQ) {
        char* fields[4];
        int age;
        AccountResult result;
        if (!SplitFields(payload, fields, 4) || !*fields[0] || !*fields[1] || !*fields[3] ||
            strlen(fields[0]) >= NAME_SIZE || strlen(fields[1]) >= NAME_SIZE || strlen(fields[3]) >= REGION_SIZE ||
            !ParseInteger(fields[2], 1, 130, &age) || strpbrk(fields[0], "\r\n") || strpbrk(fields[3], "\r\n")) {
            SendError(sock, "ID와 비밀번호는 각각 1~63바이트, 나이는 1~130, 지역명은 1~127바이트로 입력하세요.");
            return;
        }

        result = RegisterAccount(fields[0], fields[1], age, fields[3]);
        if (result == ACCOUNT_NO_MATCH) SendError(sock, "이미 사용 중인 아이디입니다.");
        else if (result == ACCOUNT_ERROR) SendError(sock, "회원정보 저장에 실패했습니다.");
        else SendText(sock, "계정이 등록되었습니다. 로그인해서 이용하세요.");
        return;
    }

    if (hdr.type == PKT_LOGOUT_REQ) {
        client->id[0] = '\0';
        SendText(sock, "로그아웃되었습니다.");
        return;
    }

    if (!client->id[0]) {
        SendError(sock, "로그인한 후 통계를 조회할 수 있습니다.");
        return;
    }

    switch (hdr.type) {
        case PKT_REQ_PROVINCE_LIST:
            BuildProvinceList(res, sizeof(res));
            break;
        case PKT_REQ_CITY_LIST:
        case PKT_REQ_03_POLICE_COUNT:
        case PKT_REQ_04_SECURITY_IDX:
            if (!ParseInteger(payload, 1, PROVINCE_COUNT, &province)) {
                SendError(sock, "선택한 시·도 번호가 올바르지 않습니다.");
                return;
            }
            if (hdr.type == PKT_REQ_CITY_LIST) BuildCityList(province, res, sizeof(res));
            else BuildPoliceAndResponse(province, res, sizeof(res));
            break;
        case PKT_REQ_01_CRIME_TOP3:
        case PKT_REQ_02_SAFETY_GRADE:
        case PKT_REQ_05_REAL_RISK:
        case PKT_REQ_06_GUIDELINE: {
            int region = ResolveRegionSelection(payload);
            if (region < 0) {
                SendError(sock, "선택한 시·군·구 번호가 올바르지 않습니다.");
                return;
            }
            if (hdr.type == PKT_REQ_01_CRIME_TOP3 || hdr.type == PKT_REQ_02_SAFETY_GRADE) {
                BuildCrimeAndSafety(region, res, sizeof(res));
            } else {
                BuildRiskAndGuide(region, res, sizeof(res));
            }
            break;
        }
        case PKT_REQ_STATION_LIST: {
            char* fields[2];
            if (!SplitFields(payload, fields, 2) || !ParseInteger(fields[0], 1, PROVINCE_COUNT, &province) ||
                strlen(fields[1]) >= REGION_SIZE || strpbrk(fields[1], "\r\n")) {
                SendError(sock, "선택한 시·도 번호 또는 검색어가 올바르지 않습니다.");
                return;
            }
            BuildStationList(province, fields[1], res, sizeof(res));
            break;
        }
        default:
            SendError(sock, "지원하지 않는 요청입니다.");
            return;
    }
    SendText(sock, res);
}


// [서버 메모리 해제] 서버가 사용한 클라이언트, 사용자, 범죄, 경찰 통계 노드를 정리하는 함수
static void CleanupResources(void) {
    while (gClients) {
        ClientNode* next = gClients->next;
        closesocket(gClients->sock);
        free(gClients);
        gClients = next;
    }
    while (gCrimes) {
        CrimeNode* next = gCrimes->next;
        free(gCrimes);
        gCrimes = next;
    }
    while (gPolice) {
        PoliceNode* next = gPolice->next;
        free(gPolice);
        gPolice = next;
    }
    if (gMutex) CloseHandle(gMutex);
    CloseAccounts();
}
