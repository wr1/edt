BUILD_DIR ?= build
BUILD_TYPE ?= Release
CMAKE ?= cmake
FILE ?= .
PREFIX ?= $(HOME)/.local

.DEFAULT_GOAL := help
.PHONY: help configure build run install clean

help: ## Show available targets
	@awk 'BEGIN { FS = ":.*## "; print "Usage: make <target> [VARIABLE=value]"; print "" } \
		/^[[:alnum:]_-]+:.*## / { printf "  %-12s %s\n", $$1, $$2 }' "$(firstword $(MAKEFILE_LIST))"
	@printf '\nVariables: BUILD_DIR (build), BUILD_TYPE (Release), CMAKE (cmake), FILE (.)\n'
	@printf '%s\n' 'Install: PREFIX (home directory/.local), DESTDIR (optional staging root)'

configure: ## Configure the CMake build
	$(CMAKE) -S . -B "$(BUILD_DIR)" -DCMAKE_BUILD_TYPE="$(BUILD_TYPE)"

build: configure ## Build edt
	$(CMAKE) --build "$(BUILD_DIR)" --parallel

run: build ## Build and open edt (FILE=path opens a directory or file)
	"$(BUILD_DIR)/edt" "$(FILE)"

install: build ## Install edt to PREFIX/bin
	$(CMAKE) --install "$(BUILD_DIR)" --prefix "$(PREFIX)"

clean: ## Remove compiled artifacts via CMake
	@if [ -f "$(BUILD_DIR)/CMakeCache.txt" ]; then \
		$(CMAKE) --build "$(BUILD_DIR)" --target clean; \
	fi
