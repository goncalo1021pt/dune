# Single entry point for the project. `make help` lists the targets.
# Standard targets (same names in every project, CI calls only these):
#   help install build test lint fmt clean ci
# Engine targets (42-style): all shared windows-shared tests ffi_smoke*
#   clean fclean re
# Godot targets: godot-ext godot-import godot-test

.DEFAULT_GOAL := help

NAME = dune
SHARED = libdune.so
SHARED_WIN = libdune.dll

SRCS_DIR = srcs

# All sources under srcs/.
ALL_SRCS = $(wildcard $(SRCS_DIR)/*.cpp $(SRCS_DIR)/**/*.cpp)

# CLI-only sources: ship in `dune`, do NOT ship in libdune.so. These hold
# the signal handler and GameDebugger singleton, both of which assume a
# single live process-wide game.
CLI_ONLY_SRCS = $(SRCS_DIR)/main.cpp $(SRCS_DIR)/sighandler.cpp $(SRCS_DIR)/debug.cpp

# FFI sources: ship in libdune.so, do NOT ship in `dune` (the C ABI symbols
# would otherwise pollute the executable's symbol table).
FFI_SRCS = $(wildcard $(SRCS_DIR)/ffi/*.cpp)

# Core engine: shared between `dune` and libdune.so + the test runner.
CORE_SRCS = $(filter-out $(CLI_ONLY_SRCS) $(FFI_SRCS), $(ALL_SRCS))

INCLUDES_DIR = includes/headers
THIRD_PARTY_DIR = includes/third_party
INCLUDES = -I $(INCLUDES_DIR) -I $(THIRD_PARTY_DIR)
HEADERS = $(wildcard $(INCLUDES_DIR)/*.hpp $(INCLUDES_DIR)/*.h $(INCLUDES_DIR)/**/*.hpp $(INCLUDES_DIR)/**/*.h)

CXX = g++
CXXFLAGS = -Wall -Wextra -Werror -g3 -std=c++17 -fPIC

# Windows cross-compile (mingw-w64). The posix thread model is mandatory:
# the FFI's FFIAsyncAdapter relies on std::thread / std::condition_variable
# (PR 4b), which are stubs under the default win32 thread model.
CXX_WIN = x86_64-w64-mingw32-g++-posix
# DUNE_BUILDING_DLL flips DUNE_API in dune_c_api.h to __declspec(dllexport)
# so the C ABI symbols are marked for export per-symbol. Consumers (the
# GDExtension wrapper, downstream tools) compile without this define and
# pick up __declspec(dllimport).
CXXFLAGS_WIN = -Wall -Wextra -Werror -g3 -std=c++17 -DDUNE_BUILDING_DLL

OBJS_DIR = objs
OBJS_DIR_WIN = objs_win

CORE_OBJS    = $(patsubst $(SRCS_DIR)/%.cpp, $(OBJS_DIR)/%.o, $(CORE_SRCS))
CLI_ONLY_OBJS = $(patsubst $(SRCS_DIR)/%.cpp, $(OBJS_DIR)/%.o, $(CLI_ONLY_SRCS))
FFI_OBJS     = $(patsubst $(SRCS_DIR)/%.cpp, $(OBJS_DIR)/%.o, $(FFI_SRCS))

# Mirror objects for the Windows build under objs_win/ so the two trees
# don't collide. Only core + ffi sources go into libdune.dll (no CLI bits).
CORE_OBJS_WIN = $(patsubst $(SRCS_DIR)/%.cpp, $(OBJS_DIR_WIN)/%.o, $(CORE_SRCS))
FFI_OBJS_WIN  = $(patsubst $(SRCS_DIR)/%.cpp, $(OBJS_DIR_WIN)/%.o, $(FFI_SRCS))

# Tests
TESTS_DIR = tests
TEST_SRCS = $(wildcard $(TESTS_DIR)/*.cpp)
TEST_OBJS = $(patsubst $(TESTS_DIR)/%.cpp, $(OBJS_DIR)/tests/%.o, $(TEST_SRCS))
TEST_BIN = $(TESTS_DIR)/run

# FFI smoke tests (pure C, link libdune.so).
FFI_SMOKE_SRC = $(TESTS_DIR)/ffi_smoke.c
FFI_SMOKE_BIN = $(TESTS_DIR)/ffi_smoke
FFI_SMOKE_INTERACTIVE_SRC = $(TESTS_DIR)/ffi_smoke_interactive.c
FFI_SMOKE_INTERACTIVE_BIN = $(TESTS_DIR)/ffi_smoke_interactive

# Tests reuse the same object files as the engine — no need to recompile.
# The C ABI surface (srcs/ffi/dune_c_api.cpp) is excluded because its
# extern "C" symbols don't make sense in a doctest binary; the snapshot
# builder is included so SnapshotBuilder/EventSerialization can be tested.
TEST_FFI_OBJS = $(filter-out $(OBJS_DIR)/ffi/dune_c_api.o, $(FFI_OBJS))
ENGINE_OBJS = $(CORE_OBJS) $(TEST_FFI_OBJS)

# Color codes
GREEN = \033[0;32m
RED = \033[0;31m
BLUE = \033[0;34m
ORANGE = \033[0;33m
NC = \033[0m

# --- Standard targets ------------------------------------------------------

help: ## Show this help
	@grep -E '^[a-zA-Z_-]+:.*?## ' $(MAKEFILE_LIST) | awk 'BEGIN {FS = ":.*?## "}; {printf "  \033[36m%-22s\033[0m %s\n", $$1, $$2}'

install: ## Fetch the godot-cpp submodule (the engine itself only needs g++ and make)
	git submodule update --init --recursive godot-cpp

build: all shared ## Build the CLI (dune) and libdune.so

test: tests ffi_smoke ffi_smoke_interactive ## Run the doctest suite and both C ABI smoke tests

# C++ warnings are already errors at build time (-Werror). lint covers the
# rest of the repo: the Python tooling must at least compile.
lint: ## Static checks (Python tooling; C++ is linted by -Werror at build)
	@python3 -m py_compile tools/*.py && echo "tools/*.py OK"

# No formatter is configured yet (adding clang-format would reformat the
# whole codebase); kept so the target set matches every other project.
fmt: ## Format code (no formatter configured yet)
	@echo "No formatter configured yet."

ci: lint test build ## Run everything the engine CI job runs

# --- Engine -------------------------------------------------------------------

all: $(NAME) ## Build the CLI binary (AI vs AI on stdout)

$(NAME): $(CORE_OBJS) $(CLI_ONLY_OBJS)
	@echo "$(GREEN)$(NAME)$(NC) compiling..."
	@$(CXX) $(CXXFLAGS) -o $(NAME) $(CORE_OBJS) $(CLI_ONLY_OBJS) $(INCLUDES)
	@echo "$(GREEN)$(NAME)$(NC) ready!"

# Shared library (PR 4a). Built from core + ffi objects only — main.cpp and
# the signal handler are deliberately absent. -fPIC is already in CXXFLAGS
# so all object files are PIC-clean.
$(SHARED): $(CORE_OBJS) $(FFI_OBJS)
	@echo "$(ORANGE)$(SHARED)$(NC) linking..."
	@$(CXX) $(CXXFLAGS) -shared -Wl,-soname,$(SHARED) -o $@ $(CORE_OBJS) $(FFI_OBJS) $(INCLUDES)
	@echo "$(ORANGE)$(SHARED)$(NC) ready!"

shared: $(SHARED) ## Build libdune.so for the Godot bridge

# Windows DLL: same source set as libdune.so, cross-compiled via mingw-w64.
# -static -static-libgcc -static-libstdc++ folds the mingw runtime into the
# DLL — no libstdc++-6.dll / libwinpthread-1.dll travelling alongside, no
# host-side Error 126 from a missing transitive dependency.
# The C ABI surface is exported per-symbol via __declspec(dllexport) (see
# DUNE_API in includes/headers/ffi/dune_c_api.h, enabled by DUNE_BUILDING_DLL
# in CXXFLAGS_WIN). That keeps libdune.dll.a tight — only dune_* entries —
# so downstream linkers (GDExtension wrapper) don't see duplicate symbols
# from the embedded winpthread/libstdc++. -Wl,--out-implib emits that import
# library for downstream code to link against.
$(SHARED_WIN): $(CORE_OBJS_WIN) $(FFI_OBJS_WIN)
	@echo "$(ORANGE)$(SHARED_WIN)$(NC) linking..."
	@$(CXX_WIN) $(CXXFLAGS_WIN) -shared -static -static-libgcc -static-libstdc++ \
		-Wl,--out-implib,$(SHARED_WIN).a \
		-o $@ $(CORE_OBJS_WIN) $(FFI_OBJS_WIN) $(INCLUDES)
	@echo "$(ORANGE)$(SHARED_WIN)$(NC) ready!"

windows-shared: $(SHARED_WIN) ## Cross-compile libdune.dll (mingw-w64)

$(OBJS_DIR)/%.o: $(SRCS_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(OBJS_DIR_WIN)/%.o: $(SRCS_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX_WIN) $(CXXFLAGS_WIN) $(INCLUDES) -c $< -o $@

$(OBJS_DIR)/tests/%.o: $(TESTS_DIR)/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(CXXFLAGS) $(INCLUDES) -c $< -o $@

$(TEST_BIN): $(ENGINE_OBJS) $(TEST_OBJS)
	@echo "$(BLUE)tests$(NC) linking..."
	@$(CXX) $(CXXFLAGS) -o $@ $^ $(INCLUDES)
	@echo "$(BLUE)tests$(NC) ready!"

tests: $(TEST_BIN) ## Build and run the doctest suite
	@./$(TEST_BIN)

# FFI smoke test: pure C, links libdune.so. Runs from the build dir with
# LD_LIBRARY_PATH=. so it finds the .so without an install step.
$(FFI_SMOKE_BIN): $(FFI_SMOKE_SRC) $(SHARED)
	@echo "$(BLUE)ffi_smoke$(NC) linking..."
	@$(CC) -Wall -Wextra -Werror -I $(INCLUDES_DIR) -o $@ $(FFI_SMOKE_SRC) -L. -ldune
	@echo "$(BLUE)ffi_smoke$(NC) ready!"

ffi_smoke: $(FFI_SMOKE_BIN) ## C ABI smoke test (v1, run to end)
	@LD_LIBRARY_PATH=. ./$(FFI_SMOKE_BIN)

# Interactive FFI smoke (PR 4b): drives a full game via the v2 surface
# (create_interactive / step / get_pending_decision / submit_decision).
$(FFI_SMOKE_INTERACTIVE_BIN): $(FFI_SMOKE_INTERACTIVE_SRC) $(SHARED)
	@echo "$(BLUE)ffi_smoke_interactive$(NC) linking..."
	@$(CC) -Wall -Wextra -Werror -I $(INCLUDES_DIR) -o $@ $(FFI_SMOKE_INTERACTIVE_SRC) -L. -ldune
	@echo "$(BLUE)ffi_smoke_interactive$(NC) ready!"

ffi_smoke_interactive: $(FFI_SMOKE_INTERACTIVE_BIN) ## C ABI smoke test (v2, step/submit)
	@LD_LIBRARY_PATH=. ./$(FFI_SMOKE_INTERACTIVE_BIN)

clean: ## Remove object files and test binaries
	@rm -rf $(OBJS_DIR) $(OBJS_DIR_WIN)
	@rm -f $(TEST_BIN) $(FFI_SMOKE_BIN) $(FFI_SMOKE_INTERACTIVE_BIN)
	@echo "$(RED)$(NAME)$(NC) OBJS cleaned!"

fclean: clean ## clean + remove dune and the shared libraries
	@rm -f $(NAME) $(SHARED) $(SHARED_WIN) $(SHARED_WIN).a
	@echo "$(RED)$(NAME)$(NC) cleaned!"

fcount:
	wc -l $(SRCS_DIR)/*.cpp $(SRCS_DIR)/**/*.cpp $(HEADERS)

re: fclean all ## Full rebuild (mandatory after header layout changes)

# --- Godot frontend ------------------------------------------------------------

GODOT ?= godot
GODOT_PROJECT = godot
JOBS ?= $(shell nproc 2>/dev/null || echo 2)
# Seconds before a hung Godot test is killed (a test that never calls quit()).
GODOT_TEST_TIMEOUT ?= 300

godot-ext: shared ## Build the GDExtension bridge (needs `make install` + scons)
	@test -f godot-cpp/SConstruct || (echo "godot-cpp missing: run 'make install'" && exit 1)
	cd gdextension && scons platform=linux target=template_debug -j$(JOBS)

# The first-ever import of the project (no .godot/ cache) crashes Godot
# 4.6.2 once when the extension is present (signal 11 on the initial scan;
# every later run is clean). Retry once and require the retry to pass.
godot-import: ## Import the Godot project (builds the .godot/ cache)
	@$(GODOT) --headless --path $(GODOT_PROJECT) --import >/dev/null 2>&1 \
		|| (echo "first import crashed (known first-scan issue), retrying" && \
		    $(GODOT) --headless --path $(GODOT_PROJECT) --import >/dev/null 2>&1)

# Headless test scripts: godot/tests/*_test.gd, each exits non-zero on failure.
# scripts_compile_test.gd compiles every committed GDScript (with autoloads
# available, which `godot --check-only` can't do).
GD_TESTS = $(sort $(wildcard $(GODOT_PROJECT)/tests/*_test.gd))

godot-test: godot-ext godot-import ## Run godot/tests/*_test.gd (incl. compiling every GDScript) and the headless bridge game
	@for t in $(GD_TESTS); do \
		echo "--- $$t"; \
		timeout $(GODOT_TEST_TIMEOUT) $(GODOT) --headless --path $(GODOT_PROJECT) -s "res://$${t#$(GODOT_PROJECT)/}" || exit 1; \
	done
	timeout $(GODOT_TEST_TIMEOUT) $(GODOT) --headless --path $(GODOT_PROJECT) -s res://scripts/headless_test.gd

.PHONY: help install build test lint fmt ci all shared windows-shared clean fclean re tests \
	ffi_smoke ffi_smoke_interactive godot-ext godot-import godot-test
