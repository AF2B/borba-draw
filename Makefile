# Single entry point for building, running, testing and checking BorbaDraw.
# `make` with no target lists what is available.

PRESET ?= release
PREFIX ?= $(HOME)/.local
SOURCES := $(shell find include src tests tools -name '*.cpp' -o -name '*.hpp' 2>/dev/null)
TIDY_SOURCES := $(filter src/%.cpp,$(SOURCES))
# Half the cores by default, so the machine stays usable while it builds; CI passes all of them.
JOBS ?= $(shell cores=$$(nproc 2>/dev/null || echo 2); echo $$(( cores > 1 ? cores / 2 : 1 )))
EXECUTABLE := ./build/$(PRESET)/src/app/borbadraw
VERSION := $(shell sed -n 's/^ *VERSION \([0-9.]*\).*$$/\1/p' CMakeLists.txt)

.DEFAULT_GOAL := help

.PHONY: help
help: ## List the targets
	@awk 'BEGIN {FS = ":.*## "} /^[a-zA-Z_-]+:.*## / {printf "  %-16s %s\n", $$1, $$2}' $(MAKEFILE_LIST)

.PHONY: install-deps
install-deps: ## Install the Arch packages needed to build (asks for sudo)
	sudo pacman -S --needed base-devel git cmake ninja clang qt6-base qt6-svg qt6-tools qt6-translations qt6-imageformats

.PHONY: configure
configure: ## Configure the build for PRESET (debug, release, asan)
	cmake --preset $(PRESET)

.PHONY: build
build: configure ## Build everything with PRESET, on JOBS cores (half of them by default)
	cmake --build --preset $(PRESET) --parallel $(JOBS)

.PHONY: run
run: build ## Open BorbaDraw
	$(EXECUTABLE)

.PHONY: test
test: build ## Run every test suite with PRESET
	ctest --preset $(PRESET) --parallel $(JOBS)

.PHONY: showcase
showcase: build ## Redraw the README showcase (docs/examples/showcase.bdraw and its PNG)
	QT_QPA_PLATFORM=offscreen ./build/$(PRESET)/tools/borbadraw_showcase resources/fonts \
		docs/examples/showcase.bdraw docs/images/showcase.png

.PHONY: bench
bench: ## Time a large traced ornament: painting, dragging, clicking, editing, saving (release)
	cmake --preset release
	cmake --build --preset release --parallel $(JOBS) --target borbadraw_bench
	QT_QPA_PLATFORM=offscreen ./build/release/tools/borbadraw_bench

.PHONY: translations
translations: configure ## Refresh translations/*.ts from the sources (lupdate)
	cmake --build --preset $(PRESET) --target update_translations

.PHONY: format
format: ## Rewrite the sources in the project style
	clang-format -i $(SOURCES)

.PHONY: format-check
format-check: ## Check the formatting without rewriting anything
	clang-format --dry-run --Werror $(SOURCES)

.PHONY: tidy
tidy: ## Static analysis of every source with clang (the lint preset), on JOBS cores
	cmake --preset lint
	cmake --build --preset lint --parallel $(JOBS)
	printf '%s\n' $(TIDY_SOURCES) | xargs -P $(JOBS) -n 1 \
		clang-tidy -p build/lint --quiet --extra-arg=-Wno-unknown-warning-option --warnings-as-errors='*'

.PHONY: lint
lint: format-check tidy ## Formatting and static analysis

.PHONY: check
check: lint test ## Formatting, static analysis and the full test run

.PHONY: install
install: build ## Install `borbadraw`, its menu entry and icon under PREFIX (default ~/.local)
	cmake --install build/$(PRESET) --prefix $(PREFIX)

.PHONY: package-windows
package-windows: ## Windows (MSVC + Qt): build, test and zip the app with its Qt runtime into dist/
	cmake --preset windows
	cmake --build --preset windows
	ctest --preset windows
	rm -rf dist && mkdir -p dist/BorbaDraw
	cmake --install build/windows --prefix dist/stage
	cp dist/stage/bin/borbadraw.exe dist/BorbaDraw/
	windeployqt --release --compiler-runtime dist/BorbaDraw/borbadraw.exe
	cd dist && cmake -E tar cf BorbaDraw-windows-x64.zip --format=zip BorbaDraw

.PHONY: installer-windows
# The version reaches Inno Setup through the environment: slash options do not survive every shell.
installer-windows: export BORBADRAW_VERSION = $(VERSION)
installer-windows: package-windows ## Windows: build the setup.exe (Inno Setup) with .bdraw file association
	iscc packaging/windows/borbadraw.iss

.PHONY: aur
aur: ## Refresh packaging/arch/.SRCINFO for the AUR (needs makepkg); you push it to the AUR
	cd packaging/arch && makepkg --printsrcinfo > .SRCINFO

.PHONY: version
version: ## Print the project version
	@echo $(VERSION)

.PHONY: clean
clean: ## Remove every build and package directory
	rm -rf build dist
