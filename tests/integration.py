import csv
import hashlib
import shutil
import socket
import sqlite3
import struct
import subprocess
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from contextlib import closing, contextmanager
from pathlib import Path


SERVER, CLIENT, DATA = (Path(arg).resolve() for arg in sys.argv[1:])
ENDPOINT = ('127.0.0.1', 9000)
HEADER = struct.Struct('<ii')
START_FLAGS = getattr(subprocess, 'CREATE_NO_WINDOW', 0)
LOGIN, LOGIN_STATUS, REGISTER, PROVINCES, CITIES, CRIME, _, POLICE, _, RISK = range(1, 11)
TEXT, ERROR, LOGOUT, STATIONS = range(12, 16)
ACCOUNT = 'integration-demo'
PASSWORD = 'local-test-password'
REGISTER_PAYLOAD = f'{ACCOUNT}\t{PASSWORD}\t22\t충남 아산시'


def read_exact(sock, size):
    message = bytearray()
    while len(message) < size:
        piece = sock.recv(size - len(message))
        assert piece, 'Server closed its connection before sending a complete response'
        message.extend(piece)
    return bytes(message)


def request(sock, kind, payload=''):
    body = payload.encode('utf-8')
    sock.sendall(HEADER.pack(kind, len(body)) + body)
    response, length = HEADER.unpack(read_exact(sock, HEADER.size))
    return response, read_exact(sock, length).decode('utf-8')


def connect():
    return closing(socket.create_connection(ENDPOINT, timeout=8))


@contextmanager
def running_server(workdir):
    log = workdir / 'server.log'
    with log.open('wb') as output:
        process = subprocess.Popen([SERVER], cwd=workdir, stdout=output, stderr=output,
                                   creationflags=START_FLAGS)
        try:
            deadline = time.monotonic() + 10
            while process.poll() is None and time.monotonic() < deadline:
                if '서버 준비 완료' in log.read_text(encoding='utf-8', errors='replace'):
                    break
                time.sleep(0.05)
            else:
                raise RuntimeError(log.read_text(encoding='utf-8', errors='replace'))
            yield
        finally:
            if process.poll() is None:
                process.terminate()
            process.wait(timeout=5)


def test_console(workdir):
    answers = '\n'.join([
        '2', 'console-demo', PASSWORD, '22', '충남 아산시', '',
        '1', 'console-demo', PASSWORD, '',
        '1', '12', '7', '',
        '2', '9', '',
        '3', '12', '7', '',
        '5', '1', '용중', '',
        '4', '', '3', '',
    ])
    result = subprocess.run([CLIENT], input=answers.encode(), capture_output=True,
                            cwd=workdir, creationflags=START_FLAGS, timeout=15, check=True)
    output = result.stdout.decode('utf-8')
    for marker in ('계정이 등록되었습니다', '로그인되었습니다', '충남 아산시] 범죄 발생 통계 현황 (2025년)',
                   '경기도] 치안 인프라 통계 현황', '실질 치안 위험도와 맞춤형 치안 가이드라인',
                   '후암로16나길 17, 용중지구대', '로그아웃되었습니다', '프로그램을 종료합니다'):
        assert marker in output, output
    subprocess.run([CLIENT], input=b'', capture_output=True, cwd=workdir,
                   creationflags=START_FLAGS, timeout=5, check=True)


def csv_rows(name):
    with (DATA / name).open(encoding='utf-8-sig', newline='') as file:
        return list(csv.reader(file))


def test_statistics(sock):
    kind, provinces = request(sock, PROVINCES)
    assert kind == TEXT and '제주특별자치도' in provinces
    kind, cities = request(sock, CITIES, '12')
    assert kind == TEXT and '충남 아산시' in cities
    assert request(sock, CITIES, '12abc')[0] == ERROR
    assert request(sock, CRIME, '12\t0')[0] == ERROR

    header, *rows = csv_rows('CrimeStats.csv')
    domestic = [i for i, name in enumerate(header[2:], 2) if not name.startswith('외국 ')]
    average = sum(int(row[i]) for row in rows for i in domestic) / len(domestic)
    asan = header.index('충남 아산시')
    total = sum(int(row[asan]) for row in rows)
    kind, crime = request(sock, CRIME, '12\t7')
    assert kind == TEXT and f'{total}건' in crime and f'{average:.1f}건' in crime
    top = sorted(rows, key=lambda row: int(row[asan]), reverse=True)[:3]
    for row in top:
        assert f'{row[0]} - {row[1]}' in crime.split('[전체 범죄 유형별 발생 현황]')[0]

    staff = [row for row in csv_rows('PoliceStats.csv')[1:] if row[2]]
    national = sum(int(row[2]) for row in staff) / sum(int(row[1]) for row in staff)
    gyeonggi = [row for row in staff if row[0].startswith('경기도')]
    kind, police = request(sock, POLICE, '9')
    assert kind == TEXT and f'{sum(int(row[1]) for row in gyeonggi)}명' in police
    assert f'{national:.1f}명' in police
    chungnam = next(row for row in staff if row[0] == '충청남도')
    score = total / average * (int(chungnam[2]) / int(chungnam[1])) / national
    kind, risk = request(sock, RISK, '12\t7')
    assert kind == TEXT and any(line.rstrip().endswith(f'{score:.2f}') for line in risk.splitlines())

    kind, stations = request(sock, STATIONS, '1\t용중')
    assert kind == TEXT and '후암로16나길 17, 용중지구대' in stations
    kind, stations = request(sock, STATIONS, '9\t')
    assert kind == TEXT and '검색 결과 357곳' in stations and '처음 12곳 표시' in stations
    assert '검색 결과 0곳' in request(sock, STATIONS, '1\tintegration-no-match')[1]


def test_accounts(workdir):
    with connect() as sock:
        assert request(sock, PROVINCES)[0] == ERROR
        assert request(sock, REGISTER, f'{ACCOUNT}\t{PASSWORD}\t0\t서울')[0] == ERROR

    def register_once():
        with connect() as sock:
            return request(sock, REGISTER, REGISTER_PAYLOAD)[0]

    with ThreadPoolExecutor(max_workers=2) as workers:
        assert sorted(workers.map(lambda _: register_once(), range(2))) == [TEXT, ERROR]

    with connect() as sock:
        assert request(sock, LOGIN, f'{ACCOUNT}\twrong') == (LOGIN_STATUS, '0')
        assert request(sock, LOGIN, f'{ACCOUNT}\t{PASSWORD}') == (LOGIN_STATUS, '1')
        test_statistics(sock)
        assert request(sock, LOGOUT)[0] == TEXT
        assert request(sock, PROVINCES)[0] == ERROR

    with closing(sqlite3.connect(workdir / 'accounts.sqlite3')) as db:
        rows = db.execute('SELECT salt, password_hash FROM accounts').fetchall()
    assert len(rows) == 2 and len({salt for salt, _ in rows}) == len(rows)
    for salt, password_hash in rows:
        assert len(salt) == 16 and password_hash == hashlib.pbkdf2_hmac('sha256', PASSWORD.encode(), salt, 600000)


def test_import(workdir):
    legacy = workdir / 'legacy.txt'
    entry = f'legacy-demo\t{PASSWORD}\t22\t서울 종로구\n'
    legacy.write_bytes((entry + 'incomplete entry\n').encode('cp949'))
    command = [SERVER, '--import-users', legacy.name]
    result = subprocess.run(command, cwd=workdir, capture_output=True, creationflags=START_FLAGS, timeout=10)
    assert result.returncode != 0
    with closing(sqlite3.connect(workdir / 'accounts.sqlite3')) as db:
        assert not db.execute("SELECT 1 FROM accounts WHERE id = 'legacy-demo'").fetchone()

    legacy.write_bytes(entry.encode('cp949'))
    for count in (1, 0):
        result = subprocess.run(command, cwd=workdir, capture_output=True,
                                creationflags=START_FLAGS, timeout=10, check=True)
        assert f'이전 계정 {count}개' in result.stdout.decode('utf-8')


def main():
    with tempfile.TemporaryDirectory(prefix='integration-', dir=SERVER.parent.parent) as temp:
        workdir = Path(temp)
        shutil.copytree(DATA, workdir / 'data')
        with running_server(workdir):
            test_console(workdir)
            test_accounts(workdir)
        test_import(workdir)
        with running_server(workdir), connect() as sock:
            assert request(sock, LOGIN, f'{ACCOUNT}\t{PASSWORD}') == (LOGIN_STATUS, '1')
            assert request(sock, LOGIN, f'legacy-demo\t{PASSWORD}') == (LOGIN_STATUS, '1')

        (workdir / 'data' / 'CrimeStats.csv').write_text('invalid,header\n', encoding='utf-8')
        result = subprocess.run([SERVER], cwd=workdir, capture_output=True, creationflags=START_FLAGS, timeout=5)
        assert result.returncode != 0 and 'CrimeStats.csv' in result.stderr.decode('utf-8')

    print('Windows client, account persistence and migration, public data and station lookup passed.')


if __name__ == '__main__':
    main()
