SHELL := /bin/sh

CXX ?= g++
GO ?= go
PYTHON ?= python3
PKG_CONFIG ?= pkg-config

BUILD_DIR ?= build
TARGET_NAME := web-usbkvm

# Detect OS across POSIX (uname -s) and Windows Make environments
ifeq ($(OS),Windows_NT)
	DETECTED_OS := Windows
else
	UNAME_S := $(shell uname -s 2>/dev/null)
	ifeq ($(UNAME_S),Darwin)
		DETECTED_OS := Darwin
	else ifeq ($(UNAME_S),Linux)
		DETECTED_OS := Linux
	else
		DETECTED_OS := $(UNAME_S)
	endif
endif

ifeq ($(DETECTED_OS),Windows)
	EXE_EXT := .exe
	HIDAPI_PKG := hidapi
	PLATFORM_CXXFLAGS := -D_WIN32_WINNT=0x0601
	PLATFORM_LDFLAGS := -lws2_32 -lpthread
	MSLIB_FILE := mslib.lib
else ifeq ($(DETECTED_OS),Darwin)
	EXE_EXT :=
	HIDAPI_PKG := hidapi
	PLATFORM_CXXFLAGS :=
	PLATFORM_LDFLAGS := -pthread -framework CoreFoundation -framework IOKit
	MSLIB_FILE := mslib.a
else
	EXE_EXT :=
	HIDAPI_PKG := hidapi-hidraw
	PLATFORM_CXXFLAGS :=
	PLATFORM_LDFLAGS := -pthread
	MSLIB_FILE := mslib.a
endif

TARGET := $(BUILD_DIR)/$(TARGET_NAME)$(EXE_EXT)
HTML_SRC := web/index.html
EMBED_SCRIPT := embed_html.py
HTML_HPP := $(BUILD_DIR)/web_index_html.hpp

MSLIB_DIR := ms-tools/lib
MSLIB_GO := $(MSLIB_DIR)/mslib.go
MSLIB_ARCHIVE := $(BUILD_DIR)/$(MSLIB_FILE)
MSLIB_HEADER := $(BUILD_DIR)/mslib.h

SRCS := \
	src/web_usbkvm.cpp \
	src/web_usbkvm_input_engine.cpp \
	src/util.cpp \
	src/mshal.cpp \
	src/i2c_util.cpp \
	src/usbkvm_mcu.cpp \
	src/usbkvm_device.cpp

OBJS := $(patsubst src/%.cpp,$(BUILD_DIR)/obj/%.o,$(SRCS))
DEPS := $(OBJS:.o=.d)

PKG_CFLAGS := $(shell $(PKG_CONFIG) --cflags $(HIDAPI_PKG) glibmm-2.4 2>/dev/null)
PKG_LIBS := $(shell $(PKG_CONFIG) --libs $(HIDAPI_PKG) glibmm-2.4 2>/dev/null)

INCLUDES := -I. -Isrc -I$(BUILD_DIR)
ifeq ($(wildcard fw),fw)
	INCLUDES += -Ifw
else
	INCLUDES += -I../fw/usbkvm/Core/Inc -I../fw/boot/Core/Inc -I../fw/common/Inc
endif

CXXFLAGS ?= -O2 -g
CXXFLAGS += -std=c++20 -Wall -Wextra -MMD -MP $(PLATFORM_CXXFLAGS) $(INCLUDES) $(PKG_CFLAGS)
LDFLAGS += $(PLATFORM_LDFLAGS) $(PKG_LIBS)

.PHONY: all clean distclean print-config

all: $(TARGET)

print-config:
	@echo "OS:       $(DETECTED_OS)"
	@echo "CXX:      $(CXX)"
	@echo "Target:   $(TARGET)"
	@echo "HIDAPI:   $(HIDAPI_PKG)"

$(BUILD_DIR) $(BUILD_DIR)/obj:
	@$(PYTHON) -c "import os, sys; os.makedirs(sys.argv[1], exist_ok=True)" "$@"

$(HTML_HPP): $(HTML_SRC) $(EMBED_SCRIPT) | $(BUILD_DIR)
	$(PYTHON) $(EMBED_SCRIPT) $(HTML_SRC) $(HTML_HPP)

$(MSLIB_ARCHIVE) $(MSLIB_HEADER): $(MSLIB_GO) | $(BUILD_DIR)
	$(GO) build -C $(abspath $(MSLIB_DIR)) -o $(abspath $(MSLIB_ARCHIVE)) -buildmode=c-archive mslib.go

$(BUILD_DIR)/obj/%.o: src/%.cpp $(HTML_HPP) $(MSLIB_HEADER) | $(BUILD_DIR)/obj
	$(CXX) $(CXXFLAGS) -c $< -o $@

$(TARGET): $(OBJS) $(MSLIB_ARCHIVE)
	$(CXX) $(OBJS) $(MSLIB_ARCHIVE) -o $@ $(LDFLAGS)

-include $(DEPS)

clean:
	@$(PYTHON) -c "import shutil, sys; shutil.rmtree(sys.argv[1], ignore_errors=True)" "$(BUILD_DIR)"

distclean: clean