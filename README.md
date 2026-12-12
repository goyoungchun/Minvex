# Minvex

**[AI 스킬](docs/API.md#ai-스킬) · [C++ API](docs/API.md) · [예시 프로젝트 8개](#예시-프로젝트) · [장면별 검증 양식](examples/QuickStart/scenes.json)**

Minvex는 AI와 개발자가 예시 씬을 바탕으로 3D 뷰어를 만들 수 있는 경량 C++20 SDK입니다. 모델을 불러오고 조작을 연결한 뒤, 같은 장면에서 화면과 동작을 수치로 확인할 수 있습니다.

*Build an interactive 3D viewer with the Minvex C++20 SDK. Start from a scene, adapt the controls and verify the result with rendered images and measurements.*

[Minvex 2.0.0 다운로드](https://github.com/goyoungchun/Minvex/releases/tag/v2.0.0) · [설치 SDK로 실행](#설치-sdk로-첫-장면-실행) · [소스에서 실행](#소스에서-빌드-및-실행) · [기존 앱에 연결](docs/API.md#sdk-연결)

## 예시 프로젝트

**편집하려면** `minvex_editor`를 열고 시작 화면 또는 **File → New Project...**에서 템플릿을 선택하세요. 차량은 쿠페와 모터사이클 중 하나를 고릅니다. 저장할 상위 폴더를 선택하면 [독립된 프로젝트](docs/API.md#예시-프로젝트로-시작하기)가 생성됩니다.

| [카메라](examples/QuickStart/CameraScene.h) | [로봇 작업대](examples/QuickStart/ProceduralScene.h) | [커넥터](examples/QuickStart/SkinningScene.h) | [고산 측량](docs/API.md#지형-격자와-측량) |
|---|---|---|---|
| ![카메라](examples/QuickStart/reference/studio-camera.png) | ![부품 이송](examples/QuickStart/reference/studio-robot.png) | ![커넥터 변형](examples/QuickStart/reference/studio-skin.png) | ![고산 지형](examples/QuickStart/reference/alpine-survey.png) |
| **[피팅룸](docs/API.md#의상-피팅-검수)** | **[차량](docs/API.md#차량-주행-시뮬레이션)** | **[경로 탐색](docs/API.md#항만-경로-탐색)** | **[물리 실험](docs/API.md#물리-실험)** |
| ![서 있는 기준 착장과 앉은 자세](examples/QuickStart/reference/fit-sit.png) | ![쿠페](examples/QuickStart/reference/studio-car.png) | ![항만 경로 탐색](examples/QuickStart/reference/studio-route.png) | ![낙하·충돌·마찰](examples/QuickStart/reference/studio-physics.png) |

**직접 조작하려면** [장면별 C++ 뷰어](docs/API.md#제품과-동작)를 실행하세요. 카메라에서는 `Space`로 회전을 멈추고 `E`로 렌즈를 분해하며 `C`로 색을 바꿉니다. GLB·glTF·OBJ·FBX 파일은 실행 파일 뒤에 경로를 붙여 엽니다.

**피팅룸**은 `minvex_fitting`에서 의상·신발·액세서리 23종을 조합합니다. `0`부터 `3`까지 서기·걷기·달리기·앉기를 선택하고 `P`로 일시정지하거나 다시 재생하세요. [로컬 FBX 팩](docs/API.md#인체-애니메이션-팩)이 있으면 같은 이름의 원본 동작을 우선 재생합니다.

## 설치 SDK로 첫 장면 실행

네이티브 Release SDK를 풀고 **`bin/minvex_quickstart`**(Windows는 `.exe`)가 있으면 바로 실행하세요. 직접 빌드할 때는 CMake 3.24 이상과 Ninja를 준비하고 `README.md`가 있는 SDK 루트에서 시작합니다.

**Windows x64**에서 SDK 파일명의 `MSVC-19.xx`와 같은 버전 계열의 Developer PowerShell x64를 엽니다.

```powershell
cmake -S share/minvex/examples/QuickStart --preset windows-release
cmake --build build/windows-release --target minvex_quickstart
./build/windows-release/minvex_quickstart.exe
```

**macOS Apple Silicon**에서 Xcode Command Line Tools를 사용합니다.

```sh
cmake -S share/minvex/examples/QuickStart -B build/macos-release -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_PREFIX_PATH="$PWD" -DMINVEX_QUICKSTART_BUILD_EXTRAS=OFF
cmake --build build/macos-release --target minvex_quickstart
./build/macos-release/minvex_quickstart
```

[다른 예제 빌드](docs/API.md#설치-sdk의-추가-예제) · [한글 경로와 컴파일러 설정](docs/API.md#windows-빌드-문제-해결)

## 소스에서 빌드 및 실행

저장소 루트에서 운영체제에 맞는 명령을 실행하세요. 처음 구성할 때 외부 의존성을 내려받습니다.

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target minvex_quickstart
./out/build/windows-release/bin/minvex_quickstart.exe
```

```sh
cmake --preset macos-release
cmake --build --preset macos-release --target minvex_quickstart
./out/build/macos-release/bin/minvex_quickstart
```

장면을 직접 편집하려면 빌드 타깃과 실행 파일 이름을 `minvex_editor`로 바꾸세요. 자동 실행 시 `minvex_quickstart --frames 3`은 세 프레임을 그린 뒤 종료합니다.

## AI에게 뷰어 요청하기

> `minvex-quickstart-validation` 스킬과 `docs/API.md`를 참고해 로봇 작업대에서 화물을 A에서 B로 옮기는 장면을 보여 줘. 이송 시작 2초 뒤 화물이 0.42 m 올라갔는지 확인하고, 전후 PNG와 JSON 결과를 남겨 줘.

[장면 검사기](docs/API.md#검사-실행과-확장)가 만든 `index.html`에서 전후 이미지를 겹쳐 보고 측정값을 확인하세요. [기능 조합 예제](docs/API.md#기능을-조합하는-방법) · [예제별 동작 기준](docs/API.md#예제별-동작-기준)

## 실행 요구사항

네이티브 뷰어는 **Windows x64**의 Direct3D 11 Feature Level 11_0 이상과 **macOS 14 이상 Apple Silicon arm64**의 Metal을 대상으로 합니다. Intel Mac은 지원 대상에서 제외됩니다. CPU 전용 SDK에서는 창 없이 모델을 검사하고 [장면을 저장](docs/API.md#모델에서-장면을-만들고-다시-열기)할 수 있습니다.

장면 복잡도와 장치에 따라 메모리와 표시 성능이 달라집니다. [프레임 제어](docs/API.md#프레임-제어) · [지원 범위](docs/API.md#지원-범위) · [로컬 SDK 설치와 테스트](docs/API.md#소스에서-sdk-설치와-테스트)

## 라이선스

Minvex 코드는 [Apache-2.0](LICENSE)을 따릅니다. [NOTICE](NOTICE)와 함께 배포하세요. 외부 의존성과 자산은 각각의 라이선스를 따르며 설치 SDK의 `share/minvex/licenses`에 고지가 있습니다.
