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
# Releases are tagged with the major version alone: v4, v5...
MAJOR := $(firstword $(subst ., ,$(VERSION)))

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
bench: ## Time a large traced ornament: engine (paint, click, edit, save) and window (pan, zoom, drag)
	cmake --preset release
	cmake --build --preset release --parallel $(JOBS) --target borbadraw_bench borbadraw_ui_bench
	QT_QPA_PLATFORM=offscreen ./build/release/tools/borbadraw_bench
	QT_QPA_PLATFORM=offscreen ./build/release/tools/borbadraw_ui_bench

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
package-windows: ## Windows (MSVC + Qt): build, test and gather the app with its Qt and Visual C++ runtime in dist/BorbaDraw
	cmake --preset windows
	cmake --build --preset windows
	ctest --preset windows
	rm -rf dist && mkdir -p dist/BorbaDraw
	cmake --install build/windows --prefix dist/stage
	cp dist/stage/bin/borbadraw.exe dist/stage/bin/*.dll dist/BorbaDraw/
	windeployqt --release --no-compiler-runtime dist/BorbaDraw/borbadraw.exe

.PHONY: installer-windows
installer-windows: package-windows ## Windows: the .msi installer (WiX 5) in the BORBA look, checked, and a .zip holding it
	cmake --build --preset windows --target installer_art
	wix build packaging/windows/borbadraw.wxs -arch x64 -culture pt-BR -wx \
		-loc packaging/windows/borbadraw.pt-BR.wxl \
		-ext WixToolset.UI.wixext -ext WixToolset.Util.wixext \
		-d Version=$(VERSION) -d ResourcesDir=resources/windows -d ArtDir=build/windows/installer_art \
		-bindpath app=$(CURDIR)/dist/BorbaDraw -o dist/BorbaDraw-$(VERSION)-x64.msi
	powershell -NoProfile -ExecutionPolicy Bypass -File packaging/windows/check-installer.ps1 \
		-Installer dist/BorbaDraw-$(VERSION)-x64.msi -App dist/BorbaDraw
	cd dist && cmake -E tar cf BorbaDraw-v$(MAJOR)-windows-x64.zip --format=zip BorbaDraw-$(VERSION)-x64.msi

.PHONY: package-arch
package-arch: ## Arch: the pacman package of this checkout (HEAD), built by makepkg into dist/arch
	rm -rf dist/arch && mkdir -p dist/arch
	git archive --format=tar.gz --prefix=borba-draw/ -o dist/arch/borba-draw.tar.gz HEAD
	cp packaging/arch/PKGBUILD dist/arch/
	cd dist/arch && BORBADRAW_SOURCE=borba-draw.tar.gz makepkg --force --nodeps --cleanbuild

WINDOWS_ICON_SIZES := 16 24 32 48 64 128 256

.PHONY: windows-icon
windows-icon: ## Redraw resources/windows/borbadraw.ico from the SVG mark, one picture per size (needs rsvg-convert, magick)
	rm -rf build/windows-icon && mkdir -p build/windows-icon
	for size in $(WINDOWS_ICON_SIZES); do \
		rsvg-convert -w $$size -h $$size resources/linux/borbadraw.svg -o build/windows-icon/$$size.png; \
	done
	magick $(foreach size,$(WINDOWS_ICON_SIZES),build/windows-icon/$(size).png) resources/windows/borbadraw.ico

.PHONY: aur
aur: ## Refresh packaging/arch/.SRCINFO for the AUR (needs makepkg); you push it to the AUR
	cd packaging/arch && makepkg --printsrcinfo > .SRCINFO

.PHONY: version
version: ## Print the project version
	@echo $(VERSION)

.PHONY: clean
clean: ## Remove every build and package directory
	rm -rf build dist
