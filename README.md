# Minvex

<p align="center">
  <img src="assets/branding/Minvex_banner_transparent.png" alt="Minvex — Lightweight 3D Graphics Engine" width="760">
</p>

**Lightweight 3D Graphics Engine**

### 한국어
C++ 애플리케이션에 3D 그래픽 기능을 간편하게 추가하는 경량 C++20 SDK 제공
GLB/glTF·OBJ·FBX 모델, Scene, Skeleton·Pose·Animation 및 렌더링 디버깅 지원  
Standalone·Embedded·Editor 실행 방식과 Low·Medium·High·Custom 품질 설정 제공

### English
Minvex is a lightweight C++20 graphics SDK for integrating 3D rendering into C++ applications.  
Supports glTF/GLB, OBJ, FBX, scenes, skeletal animation, and rendering diagnostics.  
Offers Standalone, Embedded, and Editor modes with Low, Medium, High, and Custom quality settings.

## C++ 프로젝트에 연결

| 하려는 작업 | CMake 타깃 | 첫 헤더 |
|---|---|---|
| Minvex가 관리하는 창에 3D 표시 | `minvex::viewer` | `<minvex/Viewer.h>` |
| 앱의 D3D11 또는 Metal 타깃에 렌더링 | `minvex::embedded` | `<minvex/EmbeddedRenderer.h>` |
| 창 없이 모델 로드·검사 | `minvex::assets` | `<minvex/Asset.h>` |
| 망토·티셔츠의 천 움직임 시뮬레이션 | `minvex::scene` | `<minvex/Scene.h>` |
| 장면을 구성하고 저장·불러오기 | `minvex::scene_io` | `<minvex/SceneIO.h>` |

### 설치 SDK로 첫 장면 실행

Windows x64 또는 macOS Apple Silicon arm64용 네이티브 Release SDK를 쓰기 가능한 폴더에 풉니다. 아래 명령에서 `<sdk>`를 SDK 루트 경로로 바꿉니다. CMake 3.24 이상과 Ninja가 필요합니다.

**Windows x64**에서는 ZIP 이름의 `MSVC-19.xx`와 같은 버전 계열의 Developer PowerShell x64를 엽니다. 설치된 Quick Start의 프리셋이 SDK 경로, Release 구성, `/MD` 런타임, Release 컴파일러 검사를 설정합니다. 빌드 결과는 SDK 루트의 `build`에 생성됩니다.

```powershell
$minvexSdk = "<sdk>"
Set-Location "$minvexSdk/share/minvex/examples/QuickStart"
cmake --preset windows-release
cmake --build --preset windows-release
& "$minvexSdk/build/windows-release/minvex_quickstart.exe" --frames 3
```

Quick Start를 다른 위치에 복사했다면 구성 전에 `$env:MINVEX_SDK_ROOT = "<sdk>"`를 지정하고 구성 명령에 `-B <빌드 경로>`를 추가합니다. 이 경우 `cmake --build <빌드 경로>`로 빌드합니다. 설치 폴더가 깊어 Windows 경로 길이 한도에 걸릴 때도 짧은 빌드 경로를 지정할 수 있습니다.

Windows 프리셋은 Developer PowerShell에 연결된 Visual Studio의 Ninja를 먼저 찾습니다. 설치 경로에 시스템 코드 페이지로 표현할 수 없는 문자가 있으면 `ninja -t wincodepage`에서 `UTF-8`을 보고하는 Ninja를 사용합니다. 구성할 때 `-DCMAKE_MAKE_PROGRAM=<ninja.exe 경로>`로 직접 지정할 수 있습니다.

콘솔이 없는 Windows 자동화에서 한글 경로를 사용하려면 Quick Start의 `Invoke-MinvexCMake.ps1`로 구성과 빌드를 실행합니다. 스크립트는 숨김 UTF-8 콘솔에서 CMake를 실행하며, CMake 경로, PATH의 MSVC·Ninja, 코드 페이지, 현재 단계와 출력을 실행 중에 표시합니다. `-TimeoutSeconds`로 대기 한도를 지정할 수 있습니다.

```powershell
$minvexCMake = (Get-Command cmake.exe).Source
./Invoke-MinvexCMake.ps1 -CMake $minvexCMake -CMakeArguments @('--preset', 'windows-release')
./Invoke-MinvexCMake.ps1 -CMake $minvexCMake -CMakeArguments @('--build', '--preset', 'windows-release')
```

**macOS Apple Silicon arm64**에서는 Release 구성과 SDK 경로를 지정합니다.

```sh
cmake -S "<sdk>/share/minvex/examples/QuickStart" -B quickstart-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 "-DCMAKE_PREFIX_PATH=<sdk>" -DMINVEX_QUICKSTART_BUILD_EXTRAS=OFF
cmake --build quickstart-build
./quickstart-build/minvex_quickstart --frames 3
```

`--frames`를 생략하면 창을 닫을 때까지 회전하는 큐브를 표시합니다. 모델 경로를 첫 인자로 주면 해당 모델을 표시합니다.

Standalone Viewer와 Editor의 **Open Model**에서 GLB/glTF를 열면 내장 스튜디오 조명이 기본으로 적용됩니다. 확산 환경광과 재질의 금속성·거칠기에 따른 반사를 Low에서도 볼 수 있습니다. Standalone에서 `--preset low`를, 외부 HDR 조명에는 `--environment studio.hdr`를 사용합니다. `--environment off`로 기존 조명 경로를 선택할 수 있습니다. [환경 조명 API](docs/API.md#hdr-환경-조명과-스튜디오)

앱 코드에서 실제 렌더 프레임 수와 제출 통계는 `Viewer::GetTelemetry()`로 확인합니다. [Viewer 실행 검사](docs/API.md#viewer-실행-검사)

Minvex C++ SDK는 `ViewerOptions::GpuPools`로 Standalone Viewer의 GPU 슬롯을 설정하고, 활성 렌더 세션에서 이미터·UI 갱신·객체별 배치 사유와 GPU 풀 점유량을 진단할 수 있습니다. [GPU 풀 설정과 진단](docs/API.md#standalone-viewer-gpu-풀)

#### GLB 정비 매뉴얼 실행

Windows의 설치된 Quick Start 디렉터리에서 전체 예제 프리셋을 구성하고 정비 매뉴얼을 실행합니다. **이전**, **다음** 버튼으로 분해·조립 순서를 살펴보고 **모델 교체** 버튼으로 GLB를 바꿉니다. 모델 영역은 드래그로 회전하고 휠로 확대·축소합니다. 안내 패널에서 휠을 돌리면 부품 목록이 스크롤됩니다.

```powershell
cmake --preset windows-release-examples
cmake --build --preset windows-release-examples --target minvex_maintenance
& "$minvexSdk/build/windows-release-examples/minvex_maintenance.exe" ../assets/MaintenanceGearbox.glb --replacement ../assets/MaintenanceGearboxAlt.glb
```

macOS에서는 위 Ninja 구성에서 `MINVEX_QUICKSTART_BUILD_EXTRAS=ON`을 지정하고 `minvex_maintenance` 타깃을 빌드합니다. 실행 파일에 SDK의 `share/minvex/examples/assets`에 있는 GLB 경로를 전달합니다. 자체 GLB를 연결하는 기준은 API 문서에서 확인할 수 있습니다. [정비 매뉴얼 Quick Start](docs/API.md#glb-정비-매뉴얼-quick-start)

#### 천 시뮬레이션 실행

`minvex_cloth`는 마네킹에 고정한 망토가 몸의 움직임, 중력과 돌풍에 반응하는 예제입니다. **W**로 바람, **Space**로 마네킹 움직임을 전환하고 **R**로 망토를 초기화합니다. C++ SDK에서 의상 메시의 정점을 고정하고 천의 밀도·늘어남·휘어짐, 몸통 캡슐과 바닥을 설정할 수 있습니다. [천 시뮬레이션 API](docs/API.md#천-시뮬레이션)

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target minvex_cloth
& .\out\build\windows-release\bin\minvex_cloth.exe
```

설치 SDK의 Quick Start 전체 예제에서도 `minvex_cloth` 타깃을 빌드할 수 있습니다.

#### 인체 애니메이션 팩 실행

로컬 Mixamo FBX 팩을 연결하면 기본 남녀 인체와 호환되는 인체 리그에서 클립을 사용할 수 있습니다. 모델에 애니메이션이 들어 있으면 그 클립을 사용합니다. Editor의 **Animation Controls**에서 클립을 선택하거나, `minvex_human_motion`에서 남녀 인체가 같은 동작을 재생하는 모습을 비교할 수 있습니다. 예제의 제자리 재생은 화면에서 두 인체를 비교하기 위한 설정입니다.

FBX를 모은 전용 디렉터리를 `MINVEX_HUMAN_ANIMATION_DIR` 환경 변수로 지정합니다. 소스 빌드에서는 `assets/human-animations` 디렉터리도 자동으로 연결합니다. Mixamo 원본은 각 사용자가 로컬에 준비하며 SDK 예제에는 동작 팩 로더가 포함됩니다. [인체 애니메이션 팩 API](docs/API.md#인체-애니메이션-팩) · [Adobe Mixamo 라이선스 안내](https://community.adobe.com/questions-696/mixamo-faq-licensing-royalties-ownership-eula-and-tos-589400)

```powershell
cmake --build --preset windows-release --target minvex_human_motion
& .\out\build\windows-release\bin\minvex_human_motion.exe
```

#### 후디와 와이드진 착장 실행

현재 소스의 `minvex_wardrobe`는 남녀 프리셋에 원본 GLB 후디와 와이드진을 M으로 맞춰 입힌 상태에서 시작합니다. 예제와 Editor는 함께 제공되는 의상·액세서리 GLB 13종의 표면, UV와 재질을 사용합니다. 원단은 경량 메시로 시뮬레이션하고 그 움직임을 원본 메시 표면에 전달합니다. **Run**, **Sit**, **Step 1/60 s**로 움직임을 살펴보고, 같은 카메라에서 **Pattern**, **Pose**, **Cloth**를 비교합니다. **Inspect contact**는 재생을 멈추고 인체 관통 깊이와 의상 삼각형 교차 수를 표시합니다. [착장 Quick Start](docs/API.md#후디와-와이드진-quick-start)

Editor에서 호환 리그가 있는 인체를 가져온 뒤 **Add garment**로 원본 의상을 입힐 수 있습니다. **Model**에서 다른 호환 인체로 바꾸면 같은 의상을 새 체형에 맞춥니다. Quick Start에는 `--bodies left.glb right.glb`로 인체 두 개를 지정할 수 있습니다. [가져온 인체 요구사항](docs/API.md#의상-제작-및-피팅)

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target minvex_wardrobe
& .\out\build\windows-release\bin\minvex_wardrobe.exe
```

캐주얼·스포츠·외출복을 남녀 착용자에게 입혀 비교하려면 `minvex_wardrobe --showcase`를 실행합니다. 처음에는 크루넥·슬림핏 티셔츠와 운동용 반바지를 입은 두 착용자가 같은 시점에 걷고, 이어서 다른 착장으로 전환됩니다. 화면에서 착장, 걷기·달리기·앉기, 정면·사선·옆면을 선택하고 현재 자세의 인체 관통을 확인할 수 있습니다. `--bodies left.glb right.glb`는 이 모드에서도 사용할 수 있습니다.

이 소스에서 빌드한 SDK는 설치된 Quick Start에 `minvex_wardrobe`와 정면·측면 기준 캡처를 포함합니다. Windows에서는 `windows-release-examples` 프리셋을, macOS에서는 전체 예제 옵션을 사용합니다.

#### 스마트 팩토리 시뮬레이션

`minvex_factory`는 공장 바닥을 클릭하면 로봇이 목적지까지 경로를 찾아 이동하는 C++ 예제입니다. **Patrol**과 **Random wander**로 행동을 바꾸고 **Close gate A/B**로 통로를 막아 보세요. 다른 통로가 있으면 우회하고, 두 통로를 모두 막으면 대기합니다. 다시 열면 기존 목적지로 이동합니다. **Add traffic**은 기존 경로에서 일시 정지와 재출발을 확인하는 조작입니다. **Pause**, **Step**, **Reset**으로 동작을 재현할 수 있습니다.

설치 SDK의 [Quick Start](#설치-sdk로-첫-장면-실행)에서 `minvex_factory` 타깃을 빌드하세요. C++ 앱에서는 CPU 전용 `minvex::simulation` 컴포넌트를 연결합니다. [시뮬레이션 API](docs/API.md#시뮬레이션-에이전트와-경로-탐색)

#### 지형 측량·적재 미리보기

현재 소스의 Quick Start 전체 예제에 `minvex_survey`와 `minvex_load_planning`이 포함됩니다. 측량 예제에서 **Shift+클릭**으로 두 점을 측정하고, **O**로 원근·직교를 바꾸고, **C**로 등고선을 표시합니다. 인자를 생략하면 산악 지형을 생성합니다. 적재 예제의 **Preview gravity**를 누르면 팔레트 가장자리에 걸친 상자가 기울고 떨어지는 과정이 청록색 윤곽으로 재생됩니다. 재생 후 **Apply result**를 눌러야 상자의 위치와 회전이 배치에 반영됩니다. **Discard**로 미리보기를 닫거나 상자를 드래그·방향키로 옮겨 새로 검사할 수 있습니다. 이 예제는 선택형 `minvex::physics` 컴포넌트를 사용합니다.

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target minvex_survey minvex_load_planning
& .\out\build\windows-release\bin\minvex_survey.exe .\examples\assets\SurveySlope.csv
& .\out\build\windows-release\bin\minvex_load_planning.exe
```

Editor의 **Window → Terrain**에서 평면 생성, 산악 프리셋, 브러시, CSV·PNG 가져오기, 등고선과 표고 측정을 사용할 수 있습니다. 지형은 Scene 파일에 함께 저장됩니다. [지형 API](docs/API.md#지형-격자와-측량) · [상자 물리](docs/API.md#상자-받침과-중력-미리보기)

#### Editor에서 장면 편집과 측정

- **Hierarchy**에서 빈 자식 객체를 만들거나, 가져온 에셋을 객체 위로 드래그해 자식으로 배치합니다. **Inspector → Model**에서 기존 객체의 모델을 교체하거나 분리할 수 있습니다.
- **Viewport → Surface Measure**에서 두 점을 클릭하면 모델 표면의 월드 좌표와 두 점 사이의 직선 거리·수평 거리·높이 차이가 표시됩니다. `F`는 선택 객체, `Shift+F`는 전체 장면을 화면에 맞춥니다.

#### GLB 조립·검사

예제를 빌드한 뒤 `minvex_inspection_viewer`에 검사할 GLB 경로를 넘깁니다. 다른 GLB도 같은 실행 파일로 열 수 있습니다.

```powershell
.\out\build\windows-release\bin\minvex_inspection_viewer.exe .\examples\assets\SharedBox.glb
```

- 모델을 클릭하거나 **Previous / Next**로 메시 노드를 고르고 **Isolate part**로 해당 부품을 표시합니다.
- **Section plane → Enable**에서 X/Y/Z 평면 하나를 켭니다. **Move − / Move +**로 이동하고 **Flip**으로 표시할 면을 바꿉니다.
- **Measure**를 켜고 보이는 두 표면을 클릭하면 직선 거리와 측정선을 표시합니다.
- **Save view**와 **Restore view**는 카메라, 부품 격리, 절단 평면, 측정점을 `<모델>.mvxinspection.json`에 저장하고 복원합니다. `--view <경로>`로 파일 위치를 지정할 수 있습니다. [검사 모듈 API](docs/API.md#조립검사-모듈)

#### 제품 옵션·호환성 확인

`minvex_product_viewer`에 제품 카탈로그를 넘깁니다. 카탈로그에서 기본 GLB, 색상·금속성·거칠기, 부착할 메시와 모델 노드, 허용 조합을 정합니다. 다른 제품에도 같은 실행 파일을 사용할 수 있습니다.

```powershell
.\out\build\windows-release\bin\minvex_product_viewer.exe .\examples\assets\AccessoryStand.mvxcatalog.json
```

**Finish**와 슬롯별 **Part**를 고르고 **Apply selection**으로 화면에 반영합니다. 예제에서는 검은 헤드폰을 Original 또는 Graphite 마감과 조합할 수 있습니다. **Save selection / Restore selection**은 적용한 조합을 기본적으로 `<카탈로그>.mvxproduct.json`에 저장하고 복원합니다. `--selection <경로>`로 저장 위치를, `--restore`로 시작 시 복원을 선택할 수 있습니다. [제품 옵션 API](docs/API.md#제품-옵션과-호환성)

#### GLB 모델 버전 비교

`minvex_comparison_viewer`에 변경 전과 변경 후 GLB를 순서대로 넘깁니다.

```powershell
.\out\build\windows-release\bin\minvex_comparison_viewer.exe .\examples\assets\MaintenanceGearbox.glb .\examples\assets\MaintenanceGearboxAlt.glb
```

**Before / After**로 같은 카메라에서 두 버전을 확인합니다. 추가는 초록, 삭제는 빨강, 이동은 주황, 메시·재질 변경은 보라색 경계로 표시합니다. **Previous part / Next part**나 모델 클릭으로 부품을 고르고 **Isolate part**로 해당 부품을 살펴볼 수 있습니다. **Frame both** 또는 `F`로 두 모델을 함께 화면에 맞춥니다. [모델 버전 비교 API](docs/API.md#모델-버전-비교)

#### 로봇·설비 상태 재생

```powershell
.\out\build\windows-release\bin\minvex_robot_replay.exe .\examples\assets\RobotArm.mvxreplay.json
```

**Play / Pause**로 관절·센서 기록을 재생합니다. 시간축, 초 단위 입력, 이벤트 이동으로 원하는 순간을 열 수 있으며, 대상이 연결된 이벤트를 선택하면 해당 모델로 카메라가 이동합니다. `--model arm.glb`를 사용하면 기록이 가리키는 관절 이름을 가진 GLB를 표시할 수 있습니다. [설비 재생 API](docs/API.md#로봇설비-상태-재생)

#### 의상 피팅 검수

```powershell
.\out\build\windows-release\bin\minvex_fit_review.exe --sizes S L
.\out\build\windows-release\bin\minvex_fit_review.exe --sizes S L --output .\out\fit-review
```

같은 체형의 두 인체에 서로 다른 사이즈의 후디와 와이드진을 입힙니다. 서기·앉기·걷기 자세에서 인체 관통 깊이와 의상끼리 교차한 위치를 표시합니다. `--output`은 고정 시점에서 자세별 BMP와 수치를 담은 `fit-review.csv`를 저장합니다. `--body female`로 체형을, `--pose seated`처럼 자세 하나를 선택할 수 있습니다. [피팅 검수 API](docs/API.md#의상-피팅-검수)
- **Window → Box Physics**에서 선택 객체를 상자 콜라이더로 추가한 뒤 받침을 검사하거나 중력과 회전을 미리 봅니다. **Apply transforms**를 누르면 장면에 반영되며, Undo 한 번으로 되돌릴 수 있습니다. 이 패널은 상자 물리 옵션을 켠 빌드에서 제공됩니다.
- **Terrain → Edit grid sample**에서 행과 열을 지정해 한 지점의 표고를 편집합니다. **Inspector → Materials**에서는 불투명·알파 마스크·알파 블렌딩을 설정합니다.
- **UI Designer → + Number**로 숫자 입력 필드를 추가하고 초기값·허용 범위·단위를 설정합니다. **Interact with UI in viewport**를 켜면 화면에서 직접 값을 입력해 확인할 수 있습니다.

#### Standalone·Embedded·Editor에서 같은 장면 열기

`minvex_scene_handoff`는 모델을 비동기로 가져와 재임포트하고, 저장한 장면을 다시 열어 사용자 키로 모델을 찾아 재임포트합니다. Standalone은 같은 UI 문서의 위젯 키에 센서 값과 버튼 동작을 연결합니다. Embedded는 호스트 텍스처에 장면과 UI를 렌더링해 PPM으로 저장합니다. 설치 SDK의 Quick Start 전체 예제에서도 같은 타깃을 빌드할 수 있습니다.

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target minvex_scene_handoff minvex_editor
$bin = './out/build/windows-release/bin'
& "$bin/minvex_scene_handoff.exe" create './examples/assets/SharedBox.glb' './out/handoff'
& "$bin/minvex_scene_handoff.exe" view './out/handoff'
& "$bin/minvex_scene_handoff.exe" capture './out/handoff' './out/handoff/embedded.ppm'
& "$bin/minvex_editor.exe" './out/handoff/recovery.mvxscene.json' --ui './out/handoff/screen.mvxui.json'
```

Editor의 **Window → UI Designer**에서 레이아웃이나 스타일을 편집한 뒤 **Save UI**를 눌러 저장합니다. `sensor.reading`과 `sensor.toggle` 키를 유지하면 Viewer를 다시 열었을 때 기존 동작이 연결됩니다. macOS에서는 `macos-release` 프리셋과 `.exe` 확장자 없는 실행 파일을 사용합니다. [장면 교환과 에셋 소유권](docs/API.md#standaloneembeddededitor-사이의-장면-교환)

### 기존 CMake 앱에 추가

프로젝트의 `CMakeLists.txt`에서 실제 앱 타깃 이름으로 `my_app`을 바꿉니다. 창 또는 네이티브 렌더링이 필요할 때 `graphics` component를 요청하면 CPU 전용 SDK를 구성 단계에서 구분할 수 있습니다.

```cmake
find_package(Minvex 1.0 CONFIG REQUIRED COMPONENTS viewer graphics)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
target_link_libraries(my_app PRIVATE minvex::viewer)
```

SDK 경로를 `CMAKE_PREFIX_PATH`에 추가하고 SDK와 같은 빌드 구성을 선택합니다. Release SDK를 다중 구성 생성기에서 쓰려면 `-DCMAKE_CONFIGURATION_TYPES=Release`로 구성한 뒤 `cmake --build build --config Release`로 빌드합니다.

위 `include()`는 MSVC·Ninja에서 설치 헤더 변경을 추적하는 데 필요한 `/showIncludes` 접두사를 설정합니다. Windows Release SDK의 초기 컴파일러 검사에서 `C1902`가 발생하면 새 빌드 디렉터리에서 `-DCMAKE_TRY_COMPILE_CONFIGURATION=Release`를 지정합니다. [CMake 컴파일러 검사 구성](https://cmake.org/cmake/help/latest/variable/CMAKE_TRY_COMPILE_CONFIGURATION.html)

SDK의 컴파일러, 아키텍처, 빌드 구성, component는 기본 경로 `share/minvex/sdk-manifest.json`에서 확인할 수 있습니다. 작업별 API와 설치 예제는 [SDK 통합 안내](docs/API.md#sdk-연결)를 참고하세요.

## 소스에서 빌드 및 실행

### Windows
**CMake 3.24+, C++20 컴파일러, Ninja, Developer PowerShell x64**

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --parallel 4
./out/build/windows-release/bin/minvex_standalone.exe "path/to/model.glb"
./out/build/windows-release/bin/minvex_editor.exe
# 같은 장면에서 PBR 비교
./out/build/windows-release/bin/minvex_rendering_enhancement.exe --preset high --pbr-on
./out/build/windows-release/bin/minvex_rendering_enhancement.exe --preset high --pbr-off
./out/build/windows-release/bin/minvex_rendering_enhancement.exe --morph
./out/build/windows-release/bin/minvex_equipment.exe
./out/build/windows-release/bin/minvex_particles.exe
./out/build/windows-release/bin/minvex_ui_overlay.exe
./out/build/windows-release/bin/minvex_fitting.exe
```

`minvex_standalone`에서 `1`~`7`은 원근·정면·후면·좌측·우측·상면·하면을 각각 선택합니다. `--view top`처럼 시작 시점을 지정할 수 있고 `F`로 전체 장면을 화면에 맞춥니다. Editor에서는 **Viewport → Camera View**에서 같은 시점을 선택하고 **Frame Selection**으로 선택한 부품이나 조립체를 화면에 맞춥니다. [C++ 카메라 API](docs/API.md#카메라-시점과-객체-프레이밍)

C++ SDK의 시네마틱 카메라는 비네트, 레터박스, 페이드 인·아웃, 카메라 흔들림, 조리개와 연동되는 플레어를 제공합니다. 네이티브 렌더러의 원근 Lit 뷰에서 수동 초점과 EV100 노출, 화면 중앙 깊이를 사용하는 자동 초점을 선택할 수 있습니다. Editor의 **Camera → Cinematic**에서 렌즈 설정을 편집하고 장면에 저장합니다. [시네마틱 카메라 API](docs/API.md#시네마틱-카메라)

PBR은 Low·Medium에서 기본으로 꺼지고 High에서 켜집니다. Editor 품질 설정의 **PBR materials**나 C++의 `QualityOverrides::Pbr`로 조절할 수 있습니다. 예제 장면에는 금속·거칠기 차이, 면적광 하이라이트, 발광 스트립, 오클루전이 적용된 바닥 틈새가 있습니다. [PBR 재질 API](docs/API.md#pbr-material)

### macOS
**macOS 14.0+ 대상 Apple Silicon arm64 · CMake 3.24+, Xcode Command Line Tools, Ninja**

```sh
cmake --preset macos-release
cmake --build --preset macos-release --parallel 4
./out/build/macos-release/bin/minvex_editor
./out/build/macos-release/bin/minvex_particles
```

### 로컬 SDK 설치

```powershell
cmake --install out/build/windows-release --config Release --prefix out/sdk-native
```

macOS에서는 `out/build/macos-release`를 사용합니다. 설치한 SDK의 `out/sdk-native`를 `CMAKE_PREFIX_PATH`에 지정합니다.

## 분야별 지원 기능

| 분야                       | 현재 지원 기능                                                                                                                                                |
| ------------------------ | ------------------------------------------------------------------------------------------------------------------------------------------------------- |
| **Asset**                | glTF/GLB, OBJ/MTL, FBX(Static·Skin·Animation·Blend Shape Bake), 검사·재임포트·Hot Reload·비동기 로딩                                                               |
| **Scene**                | 객체 계층·Transform, 모델 인스턴스 공유, 소켓·부착 노드, 지형과 파티클 설정을 포함하는 Scene 저장·불러오기 |
| **Mesh**                 | Static/Skeletal Mesh, GPU Skinning, 정점당 최대 4개 Bone 영향                                                                                                   |
| **Morph**                | Morph Target, GPU Morph, 노드별 독립 Weight, Weight Animation                                                                                                |
| **Material·Lighting**    | Base Color·Texture·Normal Map, 독립 Ambient·Directional·Point·Spot·LTC Rect Light, Sun Basic/PCF/PCSS·Point/Spot Hard/PCF 그림자, HDR·FXAA                                                            |
| **PBR**                  | Metallic/Roughness, HDR 발광, 앰비언트 오클루전, HDR 환경 조명과 내장 스튜디오, 품질별 직접광 PBR |
| **Camera**               | Perspective/Orthographic, Orbit·Pan·Zoom, 자동 Focus, Standalone Viewer·Editor Bounds Picking                                                             |
| **화면 UI**                | 텍스트·버튼·패널·숫자 입력, 시스템/Font 폴더 폰트, 계층·Row/Column/Grid 자동 배치·Fixed/Fill/Hug·scroll/clip, 리치텍스트, UI Undo/Redo, 상태별 디자인, UI Designer·별도 UI 파일                      |
| **Skeleton·Pose**        | Bone Transform, Reference/Full/Partial Pose, Override, Pose 저장·불러오기, Shared Skeleton·Leader Pose 의상/파츠 동기화                                              |
| **Animation**            | Clip 재생·정지·반복·역재생, 속도·시간 제어, Pose Blending·채널 마스크, Blend1D/Blend2D, Additive Animation·Joint Mask, Animation Event, Clip Cross-fade, Timeline Scrubbing |
| **Particles**            | 이벤트·서브 이미터, 평면·지형·메시 충돌, Sprite·Mesh·Ribbon·Beam, PNG 플립북, GPU 스프라이트 모션, 모듈 그래프와 Editor 미리보기 |
| **실행 방식**                | Standalone Viewer, Embedded Runtime, Editor                                                                                                             |
| **Editor UX**            | OS 파일 탐색기, Quick Open, Drag & Drop, Asset Browser, Hierarchy, Inspector, Gizmo, Blend Tree·Additive·Event Track·Leader Pose·소켓 편집, Undo/Redo            |
| **Debugging**            | Wireframe, Normal·UV·Depth, Skeleton·Bone Weight, Shadow Map·Blocker·Penumbra·Visibility, Bounding Box, GPU Resource Inspector                          |
| **Quality**              | Low·Medium·High·Custom, 프로파일 저장·불러오기, 지원 기능 검사·Fallback                                                                                                 |
| **Hardware·Performance** | CPU/GPU/OS 정보, FPS·Frame Time, 메모리 사용량·예산, 품질 추천                                                                                                        |
| **Optimization**         | Frustum Culling, Rigid LOD, Static Instancing, Vertex Cache/Fetch·LOD 배치 최적화, 선택적 Overdraw 최적화, 16비트 GPU index, BC3, On-Demand Rendering                                                              |
| **SDK**                  | C++20, CMake 설치·연결, Facade API, Result/Error, 공식 예제, CPU-only 구성                                                                                        |
| **Python**               | CPython 3.12, Viewer·Scene·Lighting·Pose·Animation·Blend Tree·Additive·Morph·Material·Quality·Event API, Wheel                                                   |
| **Web**                  | WebAssembly·WebGL2 Canvas, JavaScript API, URL·파일·메모리 로딩, Animation·Blend Tree·Additive·Event·Morph·PBR, Context 복구                                     |
| **Platform**             | Windows x64 / D3D11, macOS Apple Silicon arm64 / Metal, Browser WebGL2                                                                        |

Editor의 **Window → Particles**에서 객체에 효과를 만들고, 이미터와 모듈을 바꾸면서 Viewport에서 확인할 수 있습니다. 고급 파티클 기능을 사용하는 씬은 v16으로 저장합니다. GPU 모션은 컴퓨트를 지원하는 네이티브 장치에서 동작하며 지원 범위를 벗어나는 구성은 CPU로 미리 봅니다. `minvex_particles`는 연기와 불꽃을 보여 주는 C++ 예제입니다. Windows x64/D3D11에서 검증했으며 macOS Metal 실행 검증이 남아 있습니다. [파티클 사용 계약](docs/API.md#파티클-효과)

Editor의 **Hierarchy → + Human**에서 남성·여성 기본 인체 모델을 추가합니다. **Inspector → Body measurements**에서 키, 몸무게, 가슴·허리·엉덩이 둘레, 팔다리와 몸통 길이 등 13개 치수를 조절할 수 있습니다. C++에서는 `minvex::assets`의 `MakeHumanModel()`로 생성하며, 장면에는 모델의 프리셋과 입력 치수가 저장됩니다. [기본 인체 모델 API](docs/API.md#기본-인체-모델) · [원본 모델 및 라이선스](NOTICE)

인체를 선택하고 **Inspector → Add garment**에서 상의, 하의, 신발, 모자·안경·헤드폰·가방을 입힐 수 있습니다. Minvex는 기본 13종의 메시를 생성합니다. 원단 패턴에는 솔기·시보리·주름과 반복 텍스처가, 신발과 액세서리에는 부품 형상과 재질색이 포함됩니다. **Garment fitting**에서 고정 패턴과 체형 맞춤을 선택하고 요청한 신발 길이와 적용된 길이를 확인할 수 있습니다. 원단 미리보기는 정착 상태와 인체 관통 위치를 표시합니다. 제작한 의상은 **Add garment → Fit imported asset**에서 입힌 뒤 **Show source alignment**로 기준 인체와 정렬된 패턴, 고정점 및 충돌 캡슐을 함께 확인할 수 있습니다. [의상 제작 및 피팅 API](docs/API.md#의상-제작-및-피팅)

## 실행 요구사항

| 항목          | 사양                                                                 |
| ----------- | ------------------------------------------------------------------ |
| **Windows** | x64, DirectX 11 Feature Level 11_0 이상                              |
| **macOS**   | Apple Silicon arm64, macOS 14.0 이상, Metal. Intel Mac은 공식 지원 대상에 포함되지 않음 |
| **메모리**     | 사용 장면과 자산 크기에 따라 달라짐                                                                |
| **개발 도구**   | CMake 3.24+, C++20 컴파일러, Ninja, 플랫폼 SDK                            |


## API와 라이선스

각 기능의 역할과 사용 방법은 [API 문서](docs/API.md)를 참고함.

Minvex 자체 코드는 [Apache-2.0](LICENSE)을 적용하며 [NOTICE](NOTICE)를 함께 제공함. 외부 의존성은 원래의 라이선스를 유지하며 설치 SDK의 `share/minvex/licenses`에서 고지를 확인할 수 있음.

## 표시 성능

Standalone에서 `--target-fps 0`을 주면 소프트웨어 FPS 제한을 해제하고 VSync를 사용합니다. 낮은 해상도와 주사율 동기화를 함께 사용하려면 `--preset low --target-fps 0`을 사용합니다.

macOS의 화면 표시에는 OS display callback·창 가림·절전 상태가 영향을 줌. 간헐적인 긴 프레임이 관측되며 일정한 최대 프레임 시간을 보장하지 않음. VSync 해제는 화면 주사율을 넘는 callback 빈도를 보장하지 않음.
