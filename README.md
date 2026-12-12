# 당신의 지역은 괜찮아요?

**동네에서 어떤 범죄가 많이 발생했고, 관할 경찰 인프라는 어떤 모습일까요?**

경찰청 공공데이터를 바탕으로 지역별 범죄 발생 건수, 경찰 인력, 지구대·파출소 주소를 조회하는 **Windows용 C 콘솔 프로그램**입니다. 선문대학교 컴퓨터공학부 C응용프로젝트(PBL) 기말 과제로 박교범이 개발했습니다.

[![Windows build and test](https://github.com/Ryoqon-dev/C_ApplicationProject_2-1_Final/actions/workflows/windows.yml/badge.svg)](https://github.com/Ryoqon-dev/C_ApplicationProject_2-1_Final/actions/workflows/windows.yml)

![실행 결과 발췌. 충남 아산시의 2025년 범죄 발생 건수와 상위 3개 유형, 결합 지수, 서울 용중지구대 주소가 표시된다.](docs/assets/preview.png)

## 주요 기능

| 콘솔 메뉴 | 확인할 수 있는 내용 |
| --- | --- |
| `1` 범죄 발생 통계 | 시·군·구별 총 발생 건수, 상위 3개와 전체 범죄 유형 순위, 국내 통계지역 평균 대비 비율 |
| `2` 치안 인프라 통계 | 시·도별 경찰 정원, 관할 인구, 경찰관 1인당 담당 인구와 전국 평균 대비 부담 비율 |
| `3` 실질 치안 위험도와 맞춤형 가이드라인 | 범죄 건수와 경찰 인프라를 결합한 참고 지수, 상위 범죄 유형별 예방 수칙 |
| `5` 지구대·파출소 찾기 | 시·도를 선택한 뒤 관서명, 주소 또는 소속 경찰서로 검색. 결과가 많으면 공개 파일 순서로 처음 12곳 표시 |

예를 들어 **아산시 범죄 통계**는 로그인 후 `1` → `12` 충남 → `7` 아산시에서 확인할 수 있습니다. **용중지구대 주소**는 `5` → `1` 서울 → `용중`으로 검색합니다. `4`번은 로그아웃입니다.

## Windows에서 실행하기

**준비물**은 Windows 10 또는 11, Git, CMake 3.24 이상, Visual Studio C++ 빌드 도구입니다. 첫 빌드에서 CMake가 지정된 SQLite 소스 아카이브를 내려받아 SHA-256을 확인합니다.

```powershell
git clone https://github.com/Ryoqon-dev/C_ApplicationProject_2-1_Final.git
cd C_ApplicationProject_2-1_Final
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

저장소 루트의 터미널 두 개에서 서버를 먼저 시작하고, 서버 준비 메시지가 뜨면 클라이언트를 실행합니다.

```powershell
# 터미널 1
.\build\bin\Release\Server.exe

# 터미널 2
.\build\bin\Release\Client.exe
```

첫 실행에서는 `2`번으로 데모 계정을 만든 뒤 `1`번으로 로그인합니다. 서버는 같은 PC의 `127.0.0.1:9000`에서 접속을 받고, 저장소 루트에 로컬 계정 DB `accounts.sqlite3`를 만듭니다.

<details>
<summary>MinGW-w64 GCC로 빌드하거나 기존 계정 가져오기</summary>

MinGW-w64 GCC, Ninja와 CMake를 `PATH`에 추가한 후 아래 명령을 실행합니다.

```powershell
cmake -S . -B build-mingw -G Ninja -DCMAKE_C_COMPILER=gcc -DCMAKE_BUILD_TYPE=Release
cmake --build build-mingw --parallel
```

서버와 클라이언트 실행 파일은 `build-mingw/bin/`에 생성됩니다. MinGW 배포판에 GNU Make가 포함되어 있다면 `mingw32-make BUILD_DIR=build-mingw`도 사용할 수 있습니다. GCC 배포판에 따라 컴파일러 설치 경로와 빌드 경로에 영문 경로가 필요할 수 있습니다.

이전 버전에서 직접 사용하던 탭 구분 `users.txt`가 있다면, 서버를 종료한 상태에서 같은 작업 디렉터리의 SQLite DB로 계정을 이관할 수 있습니다. 이미 있는 아이디는 기존 DB의 계정을 우선하고, 원본 파일은 사용자가 관리합니다.

```powershell
.\build\bin\Release\Server.exe --import-users users.txt
```

</details>

## 오픈소스와 공공데이터 활용

| 제출 항목 | 프로젝트에서 사용한 내용 |
| --- | --- |
| **오픈소스 도구** | [Git](https://git-scm.com/)으로 버전 관리, [GCC](https://gcc.gnu.org/)로 C 컴파일, [GNU Make](https://www.gnu.org/software/make/)와 [CMake](https://cmake.org/)로 빌드, CTest와 Python으로 실행 검증 |
| **오픈소스 라이브러리** | [SQLite](https://sqlite.org/cintro.html) C API로 로컬 회원가입·로그인 데이터 관리. 준비된 SQL 문과 ID 기본 키로 사용자 입력과 중복 가입을 처리 |
| **공공데이터 / OpenAPI** | 경찰청의 범죄 발생, 경찰 인력, 지구대·파출소 주소 CSV를 서버가 구동 시 읽어 순위·지수·주소 검색에 활용 |

### 데이터 출처와 기준일

| 제공기관 및 원본 | 기준 | 저장소 파일과 활용 |
| --- | --- | --- |
| [경찰청 범죄 발생 지역별 통계](https://www.data.go.kr/data/3074462/fileData.do) | 2025-12-31 | [CrimeStats.csv](data/CrimeStats.csv) · 국내 통계지역 229개, 범죄 유형 38개 |
| [경찰청 전국 시도별 경찰관 1인당 담당 인구수 현황](https://www.data.go.kr/data/3073020/fileData.do) | 2020-05-07 공개 자료 | [PoliceStats.csv](data/PoliceStats.csv) · 시·도 인프라 비교, 경기남부·북부 합산 |
| [경찰청 전국 지구대 파출소 주소 현황](https://www.data.go.kr/data/15077036/fileData.do) | 2025-12-31 | [PoliceStations.csv](data/PoliceStations.csv) · 지구대 631곳, 파출소 1,416곳 |

세 자료의 출처는 공공데이터포털이며 각 페이지에 이용허락범위가 표시되어 있습니다. 저장소의 CSV는 원본의 값을 유지하면서 UTF-8로 변환했습니다. 자료가 함께 제공되어 최초 빌드 이후 프로그램을 오프라인에서 실행할 수 있습니다.

## 지표 계산과 해석

| 지표 | 계산 방식 | 화면 등급 |
| --- | --- | --- |
| 범죄 건수 비율 | 선택 지역 발생 건수 ÷ 국내 통계지역 229개의 평균 발생 건수. 해외 분류는 평균에서 제외 | 0.70 미만 안전 · 0.70 이상 1.20 미만 주의 · 1.20 이상 위험 |
| 경찰 인프라 부담 비율 | 해당 시·도의 관할 인구 ÷ 경찰 정원으로 1인당 담당 인구를 구한 뒤, 전체 지방청 합계에서 구한 1인당 담당 인구로 나눔 | 1.00 초과 시 평균보다 담당 인구가 많음 |
| 실질 치안 위험도 | 범죄 건수 비율 × 선택 지역의 상위 시·도 경찰 인프라 부담 비율 | 0.90 미만 낮음 · 0.90 이상 1.40 미만 보통 · 1.40 이상 높음 |

등급은 이 프로젝트에서 정의한 참고 지표입니다. 범죄 건수는 지역 인구로 보정하지 않으며, 결합 지수는 서로 다른 시점의 통계를 사용합니다. 경찰 인력 지표는 정원과 관할 인구를 바탕으로 하므로 실제 출동시간이나 개인의 피해 확률을 나타내지 않습니다.

## 구조와 검증

```mermaid
flowchart LR
    C[Client.exe<br/>콘솔 입력과 결과 표시] <-->|Winsock TCP| S[Server.exe<br/>세션 관리와 통계 계산]
    D[경찰청 CSV 3종] --> S
    S <--> A[(SQLite 로컬 계정 DB)]
```

- [`Client.c`](Client.c)와 [`Common.h`](Common.h)는 콘솔 메뉴, UTF-8 입출력, 공통 패킷 규칙을 담당합니다.
- [`Server.c`](Server.c)는 연결 리스트와 최대 힙으로 통계를 처리하고, [`DataFile.c`](DataFile.c)는 CSV의 인코딩, 따옴표, 열을 검증합니다.
- [`Accounts.c`](Accounts.c)는 SQLite에 계정을 저장하며, 비밀번호는 Windows CNG를 통해 임의 솔트와 PBKDF2-HMAC-SHA256으로 처리합니다.
- [설계 및 요구사항 문서](docs/planning/)에는 최초 제출 당시 계획서, 요구사항 분석서, 흐름도가 있습니다.

Python 3을 설치한 뒤 빌드하면 CTest에 통합 검증이 등록됩니다. 실제 서버와 클라이언트로 가입·로그인·로그아웃, 중복 가입, 이전 계정 이관, 통계 계산과 한글 주소 검색을 확인합니다. 테스트는 실행 중인 서버가 없는 상태에서 실행합니다.

```powershell
ctest --test-dir build -C Release --output-on-failure --no-tests=error
```
