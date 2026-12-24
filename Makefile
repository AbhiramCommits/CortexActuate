.PHONY: all host arm test sil emulate check clean format help

all: host test

host:
	mkdir -p build-host
	cd build-host && cmake -DCORTEXACTUATE_TARGET=HOST .. && cmake --build .

arm:
	mkdir -p build-arm
	cd build-arm && cmake -DCMAKE_TOOLCHAIN_FILE=../cmake/arm-none-eabi-toolchain.cmake -DCORTEXACTUATE_TARGET=STM32F407 .. && cmake --build .

test: host
	cd build-host && ctest --output-on-failure

sil: host
	for t in sil/traces/*.csv; do build-host/cortexactuate_sil --trace $$t || exit 1; done
	sh tools/verify_determinism.sh

emulate: host arm
	python3 emulation/run.py

check: test sil emulate
	python3 tools/check_budgets.py
	clang-format --dry-run -Werror $$(find src include test sil -name "*.cpp" -o -name "*.hpp")

clean:
	rm -rf build-host build-arm reports /tmp/nominal.bin /tmp/dropout.bin /tmp/corrupt.bin

format:
	clang-format -i $$(find src include test sil -name "*.cpp" -o -name "*.hpp")

help:
	@echo "Targets:"
	@echo "  make host       - Build SIL harness and tests"
	@echo "  make arm        - Build ARM firmware (needs arm-none-eabi-gcc and newlib)"
	@echo "  make test       - Run unit tests"
	@echo "  make sil        - Run all traces through SIL"
	@echo "  make emulate    - Run the firmware in Renode and compare it with the SIL"
	@echo "  make check      - Run all checks (tests, SIL, emulation, budgets, format)"
	@echo "  make format     - Auto-format all sources"
	@echo "  make clean      - Remove all build artifacts"
