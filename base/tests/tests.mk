# SPDX-License-Identifier: MPL-2.0
# fm1-base's tests as make rules.
#
# base/tests/run_tests.sh is the vendored definition of which tests exist and what each one runs; it is *not*
# replaced. It grew two lines of interface (LIST=1 prints the names in its own order, ONLY=NAME runs that one), so
# make owns the ordering, the parallelism and the logs while every test body stays where upstream keeps it:
#
#   make test-base            every test, four at a time (JOBS=1 for one at a time)
#   make -j4 test-base        the same, via make's own jobserver
#   make base-test NAME       one test, its log in base/template/build/tests/NAME.log
#
# What the rules track is the *build* the tests need (the template's package and host simulator): on a warm tree they
# are up to date and the suite is only tests; on a clean one they are built first instead of the update-path tests
# silently skipping.
BASE_OUT := base/template/build/tests
BASE_TEMPLATE := base/template/build/template.bin
BASE_PKG := base/template/build/template.fwsc
BASE_OTA := base/template/build/loader/ota.bin
BASE_HOST := base/template/build/host/template_host
BASE_SRC := $(shell cd $(ROOT) && git ls-files base 2>/dev/null)
# (`LIST=1` runs the script's own prelude and prints one name a line; anything with a space or a slash in it is not a
# name -- the Bluetooth sub-suite's own lines go to that target's log)
BASE_NAMES := $(shell cd $(ROOT) && LIST=1 sh base/tests/run_tests.sh 2>/dev/null | grep -E '^[A-Za-z0-9_.-]+$$')
BASE_TEST_TARGETS := $(addprefix base-test-,$(BASE_NAMES))

# (the test targets are NOT listed in .PHONY: a phony target gets no implicit-rule search, which would leave the
# pattern rule below without a recipe. base-tests-build is phony, so every test is always out of date and runs.)
.PHONY: base-tests base-tests-build

$(BASE_TEMPLATE) $(BASE_PKG) $(BASE_OTA): $(BASE_SRC) base/template/fm1.toml
	+@cd $(ROOT)/base && PYTHON=$(PYTHON) $(PYTHON) tools/build.py template >/dev/null
	@touch $(BASE_TEMPLATE)

$(BASE_HOST): $(BASE_SRC) base/template/fm1.toml
	+@cd $(ROOT)/base && PYTHON=$(PYTHON) $(PYTHON) tools/build.py template --host >/dev/null
	@touch $(BASE_HOST)

# The template's host simulator is what the script tests need; the *package* is not a prerequisite because the
# vendored template's firmware build does not complete in this tree ("build: bin/clang failed", no diagnostic), so the
# two update-path tests (update-loader, ota-entry) have always printed "skip update path" here instead of running --
# a coverage hole this rule makes visible rather than papering over (see docs: the base suite's update path). Building
# it needs the template's own build debugged first; it is not this port's business.
base-tests-build: $(BASE_HOST)
	@:

base-tests: $(BASE_TEST_TARGETS)
	@echo "  base tests: $(words $(BASE_NAMES))"

# one test: the script logs it to $OUT/NAME.log and prints the same "  ok"/"  FAIL" line the serial suite did. A name
# that produces neither did not run (the environment changed under us: no node, no template): that is a failure here,
# never a quiet pass.
# Tests that share one directory, in the order they must run: under -j the round 2026-12-07's base run met the race
# between them (a mirror viewer reading a stream the mirror test had not written yet, a font test comparing a full.bin
# another had just truncated, host-flash-load's image not there yet). A prerequisite with no recipe: the pattern rule
# below still supplies the name's own body.
base-test-mirror-viewer base-test-mirror-png: base-test-mirror
base-test-flash-image: base-test-host-flash-dump
base-test-host-flash-load: base-test-flash-image
base-test-font-pack: base-test-font-trim
base-test-font-cache: base-test-font-pack

base-test-%: base-tests-build
	+@mkdir -p $(ROOT)/$(BASE_OUT)
	+@cd $(ROOT) && ONLY=$* sh base/tests/run_tests.sh > $(BASE_OUT)/$*.out 2>&1 || { \
	    echo "  FAIL $* (see $(BASE_OUT)/$*.log)"; tail -15 $(BASE_OUT)/$*.out | sed 's/^/       /'; exit 1; }
	+@cd $(ROOT) && if grep -q "^  ok   $*$$" $(BASE_OUT)/$*.out; then echo "  ok   $*"; \
	    else echo "  FAIL $*: the suite ran nothing for it (see $(BASE_OUT)/$*.out)"; exit 1; fi
