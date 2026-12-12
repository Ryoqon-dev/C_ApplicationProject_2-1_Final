CMAKE ?= cmake
BUILD_DIR ?= build
GENERATOR ?= Ninja

.PHONY: all configure server client clean rebuild run-server run-client test

all: configure
	$(CMAKE) --build "$(BUILD_DIR)" --parallel

configure:
	$(CMAKE) -S . -B "$(BUILD_DIR)" -G "$(GENERATOR)" -DCMAKE_BUILD_TYPE=Release

server Server.exe: configure
	$(CMAKE) --build "$(BUILD_DIR)" --target Server

client Client.exe: configure
	$(CMAKE) --build "$(BUILD_DIR)" --target Client

clean:
	if exist "$(BUILD_DIR)\CMakeCache.txt" $(CMAKE) --build "$(BUILD_DIR)" --target clean

rebuild:
	$(MAKE) clean
	$(MAKE) all

run-server: server
	"$(BUILD_DIR)\bin\Server.exe"

run-client: client
	"$(BUILD_DIR)\bin\Client.exe"

test: all
	ctest --test-dir "$(BUILD_DIR)" --output-on-failure --no-tests=error
