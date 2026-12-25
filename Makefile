BUILD_DIR ?= build

.PHONY: all build test selfhost cpp-oracle doctor install clean stage2-proof
all: build

build:
	BUILD_DIR=$(BUILD_DIR) ./scripts/build.sh

selfhost:
	bash ./scripts/bootstrap-native.sh

cpp-oracle:
	NOQERI_WITH_CPP_ORACLE=1 BUILD_DIR=$(BUILD_DIR) ./scripts/build.sh

test: build
	./scripts/test_core.sh

doctor: cpp-oracle
	./$(BUILD_DIR)/noqeri doctor

install: cpp-oracle
	BUILD_DIR=$(BUILD_DIR) ./scripts/install.sh

stage2-proof:
	node scripts/bootstrap-stage2.mjs

clean:
	rm -rf $(BUILD_DIR) build-selfhost-native
