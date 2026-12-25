# RESON-8: native pi32v2 LLVM firmware, existing SDK packaging inputs.
.DEFAULT_GOAL := build
ROOT := $(abspath $(dir $(lastword $(MAKEFILE_LIST))))
WORKSPACE ?= $(abspath $(ROOT)/..)
AC79_SDK ?= $(WORKSPACE)/.jieli-image/fw-AC79_AIoT_SDK
PYTHON ?= $(WORKSPACE)/tools/py-raqm.sh
PI32V2_LLVM ?= $(ROOT)/build/pi32v2-llvm-23.1.8-5
UV ?= uv
PORT ?=
JOBS ?= 4
export AC79_SDK PYTHON PI32V2_LLVM WORKSPACE

.PHONY: help setup build host compdb web test test-san test-base check lint lint-demos lint-headroom docs-check repo-check env info backup flash
help:
	@echo "make setup/build/host/web/test/test-san/test-base/check/lint/env"
	@echo "make lint-demos [DEMOS='harbor tirta']  (default: all demos)"
	@echo "make lint-headroom  (every demo song's peaks against the sinks: after tools/demos/, tools/presets/ or fixq.h)"
	@echo "make info/backup/flash PORT='unique MIDI port name'"
	@echo "LLVM firmware only; AC79_SDK and PYTHON may be overridden. No submodules."
setup: repo-check
	sh tools/setup.sh
build: setup
	sh tools/build.sh
	"$(PYTHON)" tools/write_build_manifest.py
host:
	sh tools/build.sh --host
# the editor's compile database (tools/build.sh writes it on every build too)
compdb:
	"$(PYTHON)" tools/gen_compdb.py
web:
	sh tools/build.sh --web
# the suite side by side, every core, a test killed past TEST_TIMEOUT seconds (180) (TEST_JOBS=1 for one at a time;
# `tests/run_parallel.py NAME...` for some of it; `sh tests/run_tests.sh` is the same suite one at a time, after
# `make host`). It builds the host before any test:
# tests/host/loom_dump_test.py refuses a reson8_host older than the app's source
test:
	$(UV) run --no-project python tests/run_parallel.py
# every scenario in a simulator built with the address and undefined-behaviour sanitizers (build/san/): memory errors only,
# what a scenario expects is make test's. Not beside make test in one tree: the scenarios write the same build/gen files
test-san:
	$(UV) run --no-project python tests/run_sanitized.py
# the base suite: make rules in base/tests/tests.mk, one target a test, the vendored script as the executor
# (JOBS=1 for one at a time; `make -j8 test-base` caps at JOBS, so set JOBS=8 for that)
test-base:
	+@$(MAKE) --no-print-directory -k -j$(JOBS) base-tests
include base/tests/tests.mk
check: repo-check docs-check lint
	git diff --check
lint:
	$(UV) run --no-project python tools/lint.py   # (every rule at once: the list is in tools/lint.py)
lint-demos:
	$(UV) run --no-project python tools/lint_demos_xy.py $(foreach demo,$(DEMOS),'$(demo)')
# the integer sinks' headroom over every demo song (make test's headroom runs the worst cases alone); it plays them, so
# the host first
lint-headroom: host
	HEADROOM_FULL=1 sh tests/host/headroom_test.sh
docs-check:
	$(UV) run --no-project python tools/check_docs.py
repo-check:
	$(UV) run --no-project python tools/check_repo.py
env:
	@echo WORKSPACE=$(WORKSPACE)
	@echo PI32V2_LLVM=$(PI32V2_LLVM)
	@echo AC79_SDK=$(AC79_SDK)
	@echo PYTHON=$(PYTHON)
info backup:
	$(UV) run --with mido --with python-rtmidi python tools/device.py $@ --port "$(PORT)"
flash: build
	$(UV) run --with mido --with python-rtmidi python tools/device.py flash --port "$(PORT)"
