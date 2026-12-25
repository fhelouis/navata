# FCP NAVATA
#   make          build/navata (riga di comando) e build/navatad (servizio audio dell'app di misura)
#   make test     prove del motore
#   make clean

UNAME := $(shell uname)
ifeq ($(UNAME),Darwin)
ARCHS ?= -arch arm64 -arch x86_64
MINOS ?= -mmacosx-version-min=11.0
AUDIOLIBS := -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
else
AUDIOLIBS := -lpthread -ldl -lm
endif

CXX      ?= clang++
CXXFLAGS := $(ARCHS) $(MINOS) -O2 -Wall -Wextra -std=c++17 -Iengine/include -Ithird_party/miniaudio
BUILD    := build

ENGINE_SRC := $(wildcard engine/src/*.cpp)
ENGINE_HDR := $(wildcard engine/include/navata/*.h)

.PHONY: all test clean

all: $(BUILD)/navata $(BUILD)/navatad

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/navata: tools/navata.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ tools/navata.cpp $(ENGINE_SRC) $(AUDIOLIBS)

$(BUILD)/navatad: tools/navatad.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ tools/navatad.cpp $(ENGINE_SRC) $(AUDIOLIBS)

$(BUILD)/navata_test: tests/navata_test.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ tests/navata_test.cpp $(ENGINE_SRC) $(AUDIOLIBS)

$(BUILD)/sound_check: tests/sound_check.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -O3 -o $@ tests/sound_check.cpp $(ENGINE_SRC) $(AUDIOLIBS)

# prove di suono lunghe (vedi tests/sound_check.cpp): build/soundcheck/suono.txt e gli ascolti
sound-check: $(BUILD)/sound_check
	$(BUILD)/sound_check all build/irref build/sorgenti build/soundcheck

$(BUILD)/reverb_test: tests/reverb_test.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ tests/reverb_test.cpp $(ENGINE_SRC) $(AUDIOLIBS)

$(BUILD)/ir_test: tests/ir_test.cpp $(ENGINE_SRC) $(ENGINE_HDR) | $(BUILD)
	$(CXX) $(CXXFLAGS) -o $@ tests/ir_test.cpp $(ENGINE_SRC) $(AUDIOLIBS)

test: $(BUILD)/navata_test $(BUILD)/reverb_test $(BUILD)/ir_test
	./$(BUILD)/navata_test
	./$(BUILD)/reverb_test
	./$(BUILD)/ir_test

clean:
	rm -rf $(BUILD)

include plugin/plugin.mk
