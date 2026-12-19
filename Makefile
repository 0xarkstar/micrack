CXX ?= clang++
ZIG ?= zig
COMMON = -std=c++17 -Isrc -Wall -Wextra -Werror -O2
TEST = $(COMMON) -DNDEBUG -fsanitize=undefined -fno-sanitize-recover=all
WIN = $(ZIG) c++ -target x86_64-windows-gnu $(COMMON) -s -DUNICODE -D_UNICODE -DNOMINMAX
GUI = -municode -Wl,--subsystem,windows -lole32 -lcomdlg32 -luuid -lcomctl32 -lavrt -luser32 -lgdi32
HEADERS = src/rack.hpp src/queue.hpp src/monitor.hpp src/vst2.hpp src/vst3.hpp src/vst3_abi.hpp
MODULES = build/lowcut.dylib build/non_plugin.dylib build/unsupported.dylib build/sidechain.dylib
APP = build/MicRack.exe
DLL = build/MicRack-LowCut.dll
VST3 = build/MicRack-Gain.vst3
VST3_MODULES = build/MicRack-Gain-test.vst3 build/non_plugin.dylib build/vst3_fault.vst3
BUNDLE = dist/MicRack-win-x64.zip

.PHONY: all test windows package driver
all: test package

build dist:
	mkdir -p $@

build/lowcut.dylib: src/lowcut.cpp src/vst2.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/%.dylib: tests/%.cpp src/vst2.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/%_test: tests/%_test.cpp $(HEADERS) | build
	$(CXX) $(TEST) $< -o $@

build/MicRack-Gain-test.vst3: src/vst3_gain.cpp src/vst3_abi.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/vst3_fault.vst3: tests/vst3_fault.cpp src/vst3_abi.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/cable_test: driver/cable.hpp

test: build/rack_test build/queue_test build/cable_test build/monitor_test build/monitor_jitter_test build/vst3_test $(MODULES) $(VST3_MODULES)
	build/rack_test $(foreach lib,$(MODULES),"$(abspath $(lib))")
	build/queue_test
	build/cable_test
	build/monitor_test "$(abspath build/lowcut.dylib)" "$(abspath build/MicRack-Gain-test.vst3)"
	build/monitor_jitter_test
	build/vst3_test $(foreach lib,$(VST3_MODULES),"$(abspath $(lib))")

build/micrack.res: src/micrack.rc src/resource.h | build
	$(ZIG) rc /c 65001 /y /fo $@ $<

$(APP): src/main.cpp src/wasapi.hpp src/editor.hpp src/resource.h $(HEADERS) build/micrack.res | build
	$(WIN) src/main.cpp build/micrack.res $(GUI) -o $@

$(DLL): src/lowcut.cpp src/vst2.hpp | build
	$(WIN) -shared $< -o $@

$(VST3): src/vst3_gain.cpp src/vst3_abi.hpp | build
	$(WIN) -shared $< -o $@

build/VST3-LICENSE.txt: src/vst3_abi.hpp | build
	sed -n '/^MIT License$$/,/^SOFTWARE\.$$/p' $< > $@

windows: $(APP) $(DLL) $(VST3)

package: windows README.md LICENSE build/VST3-LICENSE.txt | dist
	zip -q -j -X $(BUNDLE) $(APP) $(DLL) $(VST3) build/VST3-LICENSE.txt README.md LICENSE
	unzip -t $(BUNDLE)
	python3 tests/check_package.py $(BUNDLE)

build/driver-lane/MicRackAudioSetup.exe: driver/install.cpp | build
	mkdir -p build/driver-lane
	$(WIN) -municode -Wl,--subsystem,windows $< -luser32 -lsetupapi -lnewdev -o $@

driver: build/cable_test build/driver-lane/MicRackAudioSetup.exe | dist
	build/cable_test
	python3 driver/build.py
