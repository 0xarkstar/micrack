# RNNoise in MicRack

MicRack builds the offline Xiph RNNoise inference engine and its quantized model into the PC café preset, the capture APO and the RNNoise plug-ins. No third-party VST binary, JUCE wrapper, training set, package manager, model server or run-time model download is required.

## Provenance

- The C implementation and headers come from [Xiph RNNoise at 70f1d256](https://github.com/xiph/rnnoise/tree/70f1d256acd4b34a572f999a05c87bf00b67730d). Only files needed for portable inference on x86-64 and arm64 are included. No CPU dispatch beyond the compiler target is enabled.
- [src/rnn.c at 372f7b4b](https://github.com/xiph/rnnoise/blob/372f7b4b76cde4ca1ec4605353dd17898a99de38/src/rnn.c) selects the network whose output layers take the last GRU state. This is the architecture used by [Werman v1.22](https://github.com/werman/noise-suppression-for-voice/commit/b2a6d34714a207e18f2501c72ed3296100160d1f).
- The model comes from the [Xiph model archive](https://media.xiph.org/rnnoise/models/rnnoise_data-4ac81c5c0884ec4bd5907026aaae16209b7b76cd9d7f71af582094a2f98f4b43.tar.gz). Its SHA-256 is the 64-digit value in the file name. Original SHA-256 for src/rnnoise_data.c is 522b6a64fded05bf85e58c06206eafe57ce7d94f3af58c725b17628b481d7890. The corresponding header is src/rnnoise_data.h from that archive. Use these together with the specified rnn.c. A different model_version from upstream main may require a different network.
- Whitespace at line ends is normalized. The seven #ifndef DISABLE_DEBUG_FLOAT blocks in the generated C file are omitted. Both build paths define DISABLE_DEBUG_FLOAT. The remaining arrays contain all weights used at run time.
- The core and model are provided under [BSD-3-Clause](COPYING). See [upstream clarification for the model](https://github.com/xiph/rnnoise/issues/284#issuecomment-7873150126). Retain [the full notices](RNNOISE-LICENSE.txt) in both binary distributions.

## 한국어

MicRack은 위에 명시된 Xiph RNNoise 추론 코드와 가중치를 직접 빌드합니다. 기존 VST 플러그인이나 외부 모델을 따로 설치할 필요가 없습니다. 원본의 신경망 구조에 맞춰 rnn.c와 모델을 함께 고정하고, 빌드에서 제외되는 디버그용 가중치만 생략했습니다. MicRack이 작성한 어댑터는 [plugins/rnnoise.hpp](../../plugins/rnnoise.hpp)에 있습니다. 바이너리를 배포할 때는 RNNOISE-LICENSE.txt에 있는 원저작자와 이용 조건을 함께 제공하세요.
