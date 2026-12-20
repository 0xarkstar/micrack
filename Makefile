CXX ?= clang++
ZIG ?= zig
COMMON = -std=c++17 -Isrc -Iplugins -Iapo -Wall -Wextra -Werror -O2
TEST = $(COMMON) -DNDEBUG -fsanitize=undefined -fno-sanitize-recover=all
WIN = $(ZIG) c++ -target x86_64-windows-gnu $(COMMON) -s -DUNICODE -D_UNICODE -DNOMINMAX
GUI = -municode -Wl,--subsystem,windows -lole32 -lcomdlg32 -luuid -lcomctl32 -lavrt -luser32 -lgdi32 -lshell32 -ladvapi32
HEADERS = src/rack.hpp src/queue.hpp src/monitor.hpp src/voice_chain.hpp src/vst2.hpp src/vst3.hpp src/vst3_abi.hpp apo/channel.hpp
MODULES = build/lowcut.dylib build/non_plugin.dylib build/unsupported.dylib build/sidechain.dylib
APP = build/MicRack.exe
SETUP = build/MicRackSetup.exe
APO = build/MicRackAPO.dll
APP_DOCS = media/MicRack-ko.jpg media/MicRack-en.jpg media/CREDITS.md BENCHMARKS.md
DLL = build/MicRack-LowCut.dll
VST3 = build/MicRack-Gain.vst3
VST3_MODULES = build/MicRack-Gain-test.vst3 build/non_plugin.dylib build/vst3_fault.vst3
BUNDLE = dist/MicRack-win-x64.zip

FX_NAMES = Limit Clean Gate Tune Echo Space RNNoise
FX_HEADERS = plugins/model.hpp plugins/rnnoise.hpp plugins/params.hpp plugins/dynamics.hpp plugins/clean.hpp plugins/tune.hpp plugins/space.hpp
FX2 = $(foreach fx,$(FX_NAMES),build/MicRack-$(fx).dll)
FX3 = $(foreach fx,$(FX_NAMES),build/MicRack-$(fx).vst3)
FX_TEST = $(foreach fx,$(FX_NAMES),build/native-$(fx).dylib build/native-$(fx).vst3)
FX_CHECKS = build/dynamics_test build/rnnoise_test build/clean_test build/tune_test build/space_test
FX_DOCS = EFFECTS.md EFFECTS.en.md third_party/rnnoise/RNNOISE-LICENSE.txt
RN = third_party/rnnoise
RN_FLAGS = -O2 -std=c99 -fvisibility=hidden -DDISABLE_DEBUG_FLOAT -I$(RN)/include -I$(RN)/src
RN_C = $(wildcard $(RN)/src/*.c)
RN_H = $(wildcard $(RN)/src/*.h $(RN)/include/*.h $(RN)/src/x86/*.h)
RN_MAC = $(patsubst $(RN)/src/%.c,build/rn-%.o,$(RN_C))
RN_WIN = $(patsubst $(RN)/src/%.c,build/rn-%.obj,$(RN_C))
FX_BUNDLE = dist/MicRack-FX-win-x64.zip

.PHONY: all test windows package effects test-effects
all: test package

build dist:
	mkdir -p $@

build/rn-%.o: $(RN)/src/%.c $(RN_H) | build
	$(CC) $(RN_FLAGS) -fsanitize=undefined -fno-sanitize-recover=all -c $< -o $@

build/rn-%.obj: $(RN)/src/%.c $(RN_H) | build
	$(ZIG) cc -target x86_64-windows-gnu $(RN_FLAGS) -c $< -o $@

build/rnnoise_test build/apo_test build/native-RNNoise.dylib build/native-RNNoise.vst3: $(RN_MAC)
$(APO) build/MicRack-RNNoise.dll build/MicRack-RNNoise.vst3: $(RN_WIN)
build/rnnoise_test: plugins/rnnoise.hpp plugins/params.hpp
build/lowcut.dylib: src/lowcut.cpp src/vst2.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/%.dylib: tests/%.cpp src/vst2.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/%_test: tests/%_test.cpp $(HEADERS) | build
	$(CXX) $(TEST) $< $(filter %.o,$^) -o $@

build/MicRack-Gain-test.vst3: src/vst3_gain.cpp src/vst3_abi.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/vst3_fault.vst3: tests/vst3_fault.cpp src/vst3_abi.hpp | build
	$(CXX) $(TEST) -dynamiclib $< -o $@

build/registration_test: apo/registration.hpp
$(APP) build/suite_test: $(FX_HEADERS)
build/apo_test: apo/plan.hpp apo/processor.hpp $(FX_HEADERS)

build/native-%.dylib: plugins/legacy.cpp src/vst2.hpp $(FX_HEADERS) | build
	$(CXX) $(TEST) -fvisibility=hidden -dynamiclib -DMR_EFFECT=$* $< $(filter %.o,$^) -o $@

build/native-%.vst3: plugins/modern.cpp src/vst3_abi.hpp $(FX_HEADERS) | build
	$(CXX) $(TEST) -fvisibility=hidden -dynamiclib -DMR_EFFECT=$* $< $(filter %.o,$^) -o $@

$(FX_CHECKS): $(FX_HEADERS)

test-effects: $(FX_CHECKS) build/suite_test $(FX_TEST)
	build/dynamics_test
	build/rnnoise_test
	build/clean_test
	build/tune_test
	build/space_test
	build/suite_test "$(abspath build)"

test: test-effects build/rack_test build/queue_test build/apo_test build/registration_test build/monitor_test build/monitor_jitter_test build/vst3_test $(MODULES) $(VST3_MODULES)
	build/rack_test $(foreach lib,$(MODULES),"$(abspath $(lib))")
	build/queue_test
	build/registration_test
	build/apo_test "$(abspath build)"
	build/monitor_test "$(abspath build/lowcut.dylib)" "$(abspath build/MicRack-Gain-test.vst3)"
	build/monitor_jitter_test
	build/vst3_test $(foreach lib,$(VST3_MODULES),"$(abspath $(lib))")

build/micrack.res: src/micrack.rc src/resource.h | build
	$(ZIG) rc /c 65001 /y /fo $@ $<

$(APO): apo/effect.cpp apo/abi.hpp apo/receiver.hpp apo/processor.hpp apo/section.hpp apo/channel.hpp $(FX_HEADERS) | build
	$(WIN) -shared $< $(filter %.obj,$^) -lole32 -luuid -ladvapi32 -o $@

build/MicRackSetup.res: $(APO)
	cd build && echo '101 RCDATA "MicRackAPO.dll"' > MicRackSetup.rc && $(ZIG) rc /y /fo MicRackSetup.res MicRackSetup.rc

$(SETUP): apo/setup.cpp apo/registration.hpp build/MicRackSetup.res
	$(WIN) -municode -Wl,--subsystem,windows $< build/MicRackSetup.res -lole32 -lshell32 -ladvapi32 -luser32 -luuid -o $@

build/apo_windows.exe: tests/apo_windows.cpp apo/abi.hpp | build
	$(WIN) -municode $< -lole32 -luuid -o $@

$(APP): apo/plan.hpp apo/section.hpp src/main.cpp src/wasapi.hpp src/editor.hpp src/resource.h $(HEADERS) build/micrack.res | build
	$(WIN) src/main.cpp build/micrack.res $(GUI) -o $@

$(DLL): src/lowcut.cpp src/vst2.hpp | build
	$(WIN) -shared $< -o $@

$(VST3): src/vst3_gain.cpp src/vst3_abi.hpp | build
	$(WIN) -shared $< -o $@

build/VST3-LICENSE.txt: src/vst3_abi.hpp | build
	sed -n '/^MIT License$$/,/^SOFTWARE\.$$/p' $< > $@

build/MicRack-%.dll: plugins/legacy.cpp src/vst2.hpp $(FX_HEADERS) | build
	$(WIN) -DMR_EFFECT=$* -shared $< $(filter %.obj,$^) -luser32 -lgdi32 -lcomctl32 -o $@

build/MicRack-%.vst3: plugins/modern.cpp src/vst3_abi.hpp $(FX_HEADERS) | build
	$(WIN) -DMR_EFFECT=$* -shared $< $(filter %.obj,$^) -o $@

windows: $(APP) $(SETUP) build/apo_windows.exe $(DLL) $(VST3) $(FX2) $(FX3)

effects: $(FX2) $(FX3) $(FX_DOCS) LICENSE build/VST3-LICENSE.txt | dist
	zip -q -j -X $(FX_BUNDLE) $(FX2) $(FX3) $(FX_DOCS) LICENSE build/VST3-LICENSE.txt
	python3 tests/check_package.py $(FX_BUNDLE) --effects

package: windows effects $(APP_DOCS) README.md README.en.md LICENSE build/VST3-LICENSE.txt | dist
	zip -q -j -X $(BUNDLE) $(APP) $(SETUP) $(DLL) $(VST3) $(FX2) $(FX3) $(FX_DOCS) build/VST3-LICENSE.txt README.md README.en.md LICENSE
	zip -q -X $(BUNDLE) $(APP_DOCS)
	unzip -t $(BUNDLE)
	python3 tests/check_package.py $(BUNDLE)
