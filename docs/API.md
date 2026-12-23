# Minvex API

**Minvex 2.2.3 · C++20 · 네임스페이스 `lv`**

**[첫 실행](../README.md) · [AI 스킬](#ai-스킬) · [에디터 템플릿](#예시-프로젝트로-시작하기) · [장면 설계와 검증](#장면-설계와-검증) · [작업별 예제](#작업별-예제-찾기) · [공개 헤더 색인](#모듈별-주요-api)**

| 필요한 결과 | 시작할 곳 | 함께 볼 API |
|---|---|---|
| 기존 앱에 3D 추가 | [CMake 연결](#sdk-연결) · [독립 창](#standalone-viewer) · [앱의 GPU 타깃](#embedded-runtime) | [소유권과 스레드](#소유권과-스레드) · [오류 처리](#오류-처리) |
| 파일 불러오기·편집·다시 열기 | [에셋과 장면](#asset-로딩과-scene-구성) · [모델 배치와 저장](#모델에서-장면을-만들고-다시-열기) | [좌표와 변환](#좌표변환-계약) · [Editor](#editor-문서-통합) · [저장 형식](#저장-형식과-호환성) |
| 제품 뷰어와 부품 조작 | [카메라](#카메라-시점과-객체-프레이밍) · [화면 UI](#화면-ui) · [표면 선택](#화면-좌표-변환과-표면-피킹) | [정비 절차](#glb-정비-매뉴얼-quick-start) · [조립 검사](#조립검사-모듈) · [간섭 검사](#3d-부품-조립-간섭-검사) · [버전 비교](#모델-버전-비교) |
| 재질·조명·야외 표현 | [PBR 재질](#pbr-material) · [스튜디오 조명](#hdr-환경-조명과-스튜디오) · [그림자](#pcss-shadow) | [지형](#지형-격자와-측량) · [대기와 구름](#구형-대기와-볼류메트릭-구름) · [수면](#수면) · [파티클](#파티클-효과) |
| 관절과 옷이 움직이는 모델 | [두 본 스키닝](#파일-없이-스켈레탈-메시-만들기) · [클립과 블렌딩](#animation--cross-fade) · [IK](#런타임-두-뼈-ik) | [인체 생성](#기본-인체-모델) · [의상 피팅](#의상-제작-및-피팅) · [천](#천-시뮬레이션) · [접촉 검수](#의상-피팅-검수) |
| 설비·물류 시뮬레이션 | [항만 경로 탐색](#항만-경로-탐색) · [물리 실험](#물리-실험) · [차량](#차량-주행-시뮬레이션) | [적재](#상자-받침과-중력-미리보기) · [로봇 기록 재생](#로봇설비-상태-재생) · [로봇 동역학](#로봇팔-작업-셀-시뮬레이션) |
| 품질과 성능 확인 | [품질](#카메라품질진단) · [안티앨리어싱](#렌더링-안티앨리어싱) · [프레임 제어](#프레임-제어) | [제출 통계](#viewer-실행-검사) · [GPU 풀](#standalone-viewer-gpu-풀) · [CPU 측정](#cpu-장면-성능-측정) |
| 다른 언어와 플랫폼 | [Python](#python-binding) · [WebAssembly](#webassembly-binding) · [macOS Metal](#macos-metal-실행-조건) | [빌드와 실행](#빌드와-실행) · [지원 범위](#지원-범위) · [배포 고지](#라이선스와-배포-고지) |

## AI 스킬

AI에 `minvex-quickstart-validation` 스킬을 지정하세요. 스킬 이름을 인식하지 못하면 아래 경로의 지침을 읽고 작업하도록 요청할 수 있습니다.

- **네이티브 릴리스 SDK**에는 `.agents/skills/minvex-quickstart-validation/SKILL.md`가 들어 있습니다.
- **소스**에서는 `examples/QuickStart/MinvexSkill.in`을 읽습니다. 직접 설치하는 네이티브 SDK에 스킬을 넣으려면 CMake 옵션 `-DMINVEX_INSTALL_DOCS=ON -DMINVEX_INSTALL_SKILL=ON`을 지정하세요.

스킬을 사용할 수 없는 환경에서는 다음 순서로 작업하세요.

1. [기능을 조합하는 방법](#기능을-조합하는-방법)에서 결과를 표시할 환경과 장면을 갱신할 주체를 선택합니다.
2. [작업별 예제](#작업별-예제-찾기)에서 입력 파일, 빌드 타깃, 공개 헤더를 확인합니다. 선택형 모듈은 설치 SDK의 `share/minvex/sdk-manifest.json`과 대조합니다.
3. [장면 설계와 검증](#장면-설계와-검증)에서 입력과 조작별 기대값·단위·허용 오차를 정합니다. 실행한 뷰어의 결과와 같은 장면을 렌더링한 이미지를 함께 확인합니다.

## 예시 프로젝트로 시작하기

`minvex_editor`의 시작 화면이나 **File → New Project...**에서 예시를 누르고 상위 폴더를 고릅니다. **Vehicle** 선택은 쿠페와 모터사이클 사이에서 전환합니다. **File → Examples**에서도 같은 템플릿을 선택할 수 있습니다. **Blank project**는 빈 작업 공간을 만듭니다.

| 카메라 | 로봇 작업대 | 커넥터 | 고산 측량 | 피팅룸 | 차량 | 경로 탐색 | 물리 실험 |
|---|---|---|---|---|---|---|---|
| `camera` | `robot` | `skin` | `survey` | `fitting` | `car` · `bike` | `route` | `physics` |

창을 열지 않고 생성하려면 실행 파일 폴더에서 다음과 같이 입력합니다. 마지막 인자는 **이미 있는 상위 폴더**입니다.

```sh
./minvex_editor --list-templates
./minvex_editor --create-project route .
./minvex_editor ./route/scenes/route.mvxscene.json
```

예시마다 새 폴더를 만들고 같은 이름이 있으면 번호를 붙입니다. `scenes`의 장면과 `assets`의 원본을 함께 옮기세요. 에디터에서는 초기 배치와 장면 데이터를 편집합니다. 코드로 구성한 형상은 로컬 GLB로 저장합니다. 커넥터의 스킨과 클립, 지형과 수면, 피팅룸의 의상 레시피도 편집할 수 있습니다. 항만 경로 재탐색이나 차량 주행처럼 앱이 매 프레임 처리하는 동작은 [각 C++ 뷰어](#제품과-동작)에서 실행합니다.

에디터는 `MINVEX_BUILD_EDITOR=ON`으로 빌드합니다. 경로 탐색은 `MINVEX_BUILD_SIMULATION`, 물리 실험은 `MINVEX_BUILD_PHYSICS`가 필요합니다. 해당 모듈을 뺀 빌드에서는 선택 카드가 비활성화됩니다.

## 장면 설계와 검증

**대표 예제 8개**는 동봉 자산으로 실행됩니다. 차량의 쿠페와 바이크를 따로 검사하면 9개 변형입니다. 플러그인 예제 [서버 랙 용량](#서버-랙-배치), [냉각 회로](#절차적-형상), [데이터센터 배기 온도](#데이터센터), [건물 에너지](#건축과-지도), [도시 교통과 온도장](#교차로와-온도장), [스마트 정류장](#스마트-정류장과-온도-입력)까지 포함하면 16개입니다. 아래 이미지에서 장면을 고른 뒤 [빌드 타깃과 입력 코드](#작업별-예제-찾기)로 이동하세요. 이미지는 첫 화면 또는 지정한 시점에 UI를 제외하고 렌더링했습니다.

| [카메라 분해](../examples/QuickStart/CameraScene.h) · `minvex_quickstart` | [로봇 작업대](../examples/QuickStart/ProceduralScene.h) · `minvex_quickstart_procedural` |
|---|---|
| ![렌즈와 상판을 분해한 카메라](../examples/QuickStart/reference/camera-amber.png) | ![이송 시작 2초 후 화물을 든 집게](../examples/QuickStart/reference/studio-robot.png) |
| `E`로 분해하고 `C`로 색을 바꿉니다. 0.8초 후 조리개와 초점 링의 광축 이동량은 각각 63mm와 122mm입니다. [조립 상태](../examples/QuickStart/reference/studio-camera.png) | `G`로 이송을 시작합니다. 2초 후 화물 상승량은 0.42m, 집게 간격은 0.30m입니다. 도착·복귀 오차는 각각 0.1mm 이내입니다. 같은 시점의 `bufferSlots`로 [GPU 버퍼 사용량](#standalone-viewer-gpu-풀)도 확인합니다. |
| **[커넥터 굽힘](../examples/QuickStart/SkinningScene.h) · `minvex_quickstart_skinning`** | **[고산 측량](../examples/QuickStart/SurveyScene.h) · `minvex_survey`** |
| ![45도로 구부린 두 본 커넥터](../examples/QuickStart/reference/studio-skin.png) | ![수면과 눈 덮인 산악 지형](../examples/QuickStart/reference/alpine-survey.png) |
| `0`·`1`·`2`로 0°·45°·90°를 고정합니다. 가중치 없는 정점은 0개, 두 본의 가중치 합과 1의 차이는 최대 0.00001입니다. | `O`로 512×448m 지형을 위에서 봅니다. 지도 중앙에서 선택한 지점의 수평 오차는 1cm, 격자 대비 표고 오차는 1mm 이내입니다. |

| [의상 비교](../examples/QuickStart/FitStudio.h) · `minvex_fitting` | [쿠페·바이크](../examples/QuickStart/VehicleScene.h) · `minvex_vehicle_preview` |
|---|---|
| ![동일 체형의 후디 M과 XL](../examples/QuickStart/reference/fit-sized.png) | ![쿠페 모델과 검수 차선](../examples/QuickStart/reference/studio-car.png) |
| [기본 착장](../examples/QuickStart/reference/studio-fitting.png)에서 B를 A에 복사한 뒤 목표 여유량을 18cm로 설정합니다. 가슴둘레 99cm인 기본 후디는 M에서 XL로 바뀌고 오차는 2cm 이내입니다. [의상 피팅 검수](#의상-피팅-검수) | [바이크](../examples/QuickStart/reference/studio-bike.png)는 `--bike`로 엽니다. 기구학 검사에서 가속 1, 좌회전 0.2를 0.01초씩 100회 입력하면 속도는 쿠페 4.65m/s, 바이크 3.65m/s입니다. [물리 주행](#차량-주행-시뮬레이션)은 별도 타깃입니다. |

| [항만 경로 탐색](../examples/QuickStart/RouteScene.h) · `minvex_route` | [물리 실험](../examples/QuickStart/PhysicsLab.h) · `minvex_physics_lab` |
|---|---|
| ![항만 화물과 운반차의 이동 경로](../examples/QuickStart/reference/studio-route.png) | ![낙하탑과 충돌·마찰 실험대](../examples/QuickStart/reference/studio-physics.png) |
| 출발 전 `G`로 중앙 통로를 닫으면 경로가 17.657 m에서 21.071 m로 늘어납니다. `B`로 우회로까지 막은 뒤 `Space`로 출발을 시도하세요. [경로와 상태 확인](#항만-경로-탐색) | `Space`로 시작합니다. 1.25 m 낙하와 비탄성 충돌, 마찰계수 0.10·0.50의 이동 거리를 함께 관찰합니다. `G`로 같은 시각의 결과를 중력 절반에서 비교하세요. [측정 방법](#물리-실험) |

### AI에게 전달할 양식

아래 항목을 채우고 [scenes.json](../examples/QuickStart/scenes.json)에서 가장 가까운 장면을 고릅니다. 카메라 제품의 길이 단위는 dm, 로봇·지형·차량·인체·항만·물리 실험·서버 랙·냉각 모듈은 m입니다. 의상 둘레는 cm로 표시합니다. 외부 모델을 쓸 때는 모델의 단위를 먼저 확인하세요.

```text
목적과 입력  로봇 작업대에서 화물을 A에서 B로 옮긴다. 내장 모델을 사용한다.
실행 환경    Windows x64 독립 창, minvex_quickstart_procedural
조작과 시점  G 입력 직전, 2초 후, 도착 후
관찰 대상    robot.payload의 월드 Y 변화와 부모 객체, 도착점과의 거리
합격 기준    2초에 0.42 ± 0.0001 m 상승, 도착 후 부모 없음, 오차 ≤ 0.1 mm
산출물       상태별 1280×720 PNG, 비교 화면 index.html, 측정값과 판정을 담은 results.json
```

### 검사 실행과 확장

**네이티브 릴리스 SDK**의 루트에서 Windows는 `./bin/minvex_scene_check.exe ./scene-results`, macOS는 `./bin/minvex_scene_check ./scene-results`를 실행합니다. `bin`과 `share/minvex/examples/assets`의 상대 위치를 유지하세요. 각 뷰어의 입력을 재현하려면 [예제별 `--exercise` 명령](#예제별-동작-기준)을 사용하세요. 별도 도구인 `minvex_wardrobe_fitting`의 창 검사는 `--exercise-window`입니다.

소스에서 SDK에 실행 파일을 포함하려면 `-DMINVEX_BUILD_EXAMPLES=ON -DMINVEX_INSTALL_VIEWERS=ON`을 지정하세요. 에디터도 함께 설치하려면 `-DMINVEX_BUILD_EDITOR=ON`을 추가합니다.

[소스 빌드](../README.md#소스에서-빌드-및-실행)를 구성한 뒤 저장소 루트에서 실행합니다. macOS의 경우 프리셋·경로를 `macos-release`로 바꾸고 `.exe`를 뺍니다. [설치 SDK의 명령](#설치-sdk의-추가-예제)은 별도 빌드 폴더를 사용합니다.

```powershell
cmake --build --preset windows-release --target minvex_scene_check
./out/build/windows-release/bin/minvex_scene_check.exe ./scene-results
```

출력 폴더의 **`index.html`**을 브라우저에서 열고 장면과 시점을 고릅니다. **첫 화면과 비교**를 누르면 경계선을 끌거나 방향키로 이동해 변화를 볼 수 있습니다. 측정 행에 마우스를 올리면 원본 키와 값을 볼 수 있습니다. 웹 서버가 필요 없으며 공유할 때는 PNG와 JSON을 포함한 폴더를 함께 전달하세요.

1. **장면과 입력**을 정합니다. `id`, `intent`, `target`, `source`, `entry`, `controls`에는 목적, 실행 타깃, 생성 함수와 조작을 적습니다. [Studio.h](../examples/QuickStart/Studio.h)의 재질·조명·받침대와 [작업대 형상](../examples/QuickStart/Workcell.h)·[커넥터 형상](../examples/QuickStart/FlexCoupling.h)을 재사용할 수 있습니다.
2. **기대값**을 적습니다. `states`는 확장자를 뺀 고유 PNG 이름 목록입니다. `measurements`에는 `"liftAt2s": {"unit":"m","min":0.4199,"max":0.4201}`처럼 양 끝을 포함한 허용 범위를 적습니다. 단위 환산은 측정 코드에서 수행합니다.
3. **같은 생성 함수**를 뷰어와 [SceneCheck.cpp](../examples/QuickStart/SceneCheck.cpp)에서 호출합니다. 새 검사 함수에서 `current_`에 장면 ID를 지정하고, 고정 시간으로 상태를 갱신한 뒤 `Capture`와 `Measure`를 호출합니다. `Run`에 이 함수를 등록하고 다시 빌드하세요. [CMake](../examples/QuickStart/StudioTargets.cmake)가 JSON 변경을 감지해 검사 기준을 갱신합니다. JSON만 바꿔 새 동작이나 외부 모델 검사가 실행되지는 않습니다.
4. **보고서와 화면**을 대조합니다. `results.json`의 `checks`에서 이름·단위·범위·실측값(`actual`)·판정(`pass`)을 확인합니다. 누락된 값은 `null`로 실패합니다. 정상 통과는 `PASS`와 종료 코드 0, 범위 이탈은 `FAIL`과 1, 실행 오류는 1, 잘못된 인자는 2입니다. 보고서를 쓸 수 있는 경우 실행 오류는 `ERROR`로 기록됩니다. 같은 폴더로 재실행하면 같은 이름의 파일을 덮어씁니다.

화면 검사는 선형 RGB8의 한 채널이라도 16 이상 차이 나는 픽셀을 셉니다. 각 PNG는 왼쪽 위 픽셀과 다른 영역이 2% 이상이어야 합니다. `changedPixels`는 첫 상태와 지정한 비교 상태의 차이입니다. 경로 탐색에서는 우회가 시작된 `route-detour`, 물리 실험에서는 기본 중력으로 2초가 지난 `physics-stop`, 나머지 장면에서는 마지막 상태를 비교합니다. 카메라의 `finishPixels`는 같은 분해 자세에서 색상만 바꾼 두 화면의 차이입니다. `frameMargin`은 조립·분해 두 자세의 제품 정점을 투영해 얻은 최소 가장자리 여백입니다. PNG는 sRGB로 저장됩니다. 렌더 품질은 이미지로 확인하고 FPS는 [프레임 제어](#프레임-제어) 기준으로 따로 측정하세요.

스마트 정류장의 `stop-graph-*` 캡처에는 [온도 그래프](#실시간-그래프)가 포함됩니다. 그래프 안에서 녹색 채널이 64 이상 달라진 픽셀을 셉니다. `graphUpdate`와 `graphReconnect`는 표본 갱신과 재연결 전후, `graphStyles`는 같은 표본을 계단·막대·점·선으로 바꿔 비교한 최소 변화량, `graphRestore`는 원래 표시로 돌아왔을 때의 차이입니다.

## SDK 연결

```cmake
cmake_minimum_required(VERSION 3.24)
project(MyViewer LANGUAGES CXX)
find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS viewer graphics)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
add_executable(my_viewer main.cpp)
target_compile_features(my_viewer PRIVATE cxx_std_20)
target_link_libraries(my_viewer PRIVATE minvex::viewer)
```

`CMAKE_PREFIX_PATH`에 SDK 루트를 지정하세요. CMake는 주 버전이 같고 요청한 버전 이상인 패키지를 선택합니다. 2.2.3만 허용하려면 `2.2.3 EXACT`를 사용하세요. SDK를 교체할 때는 같은 빌드의 헤더와 정적 라이브러리를 함께 사용하고, 새 빌드 폴더에서 앱과 관련 모듈을 다시 빌드하세요. [파일 형식 호환성](#저장-형식과-호환성)

**2.0·2.1 앱을 2.2로 옮길 때** 기존 컴포넌트만 사용하는 앱은 `find_package(Minvex 2.0 CONFIG REQUIRED ...)`의 버전 조건을 유지할 수 있습니다. `2.0.0 EXACT`로 고정한 경우에는 버전 조건을 변경하세요. 버전이 다른 바이너리의 혼용은 지원하지 않습니다. 장면과 UI를 옮길 때는 외부 모델과 글꼴 폴더의 상대 위치를 유지하세요.

| 통합 목적 | 요청할 컴포넌트 | 관련 예제 |
|---|---|---|
| 독립 창과 카메라·입력 | `viewer graphics` | [Standalone Viewer](#standalone-viewer) |
| 앱이 관리하는 GPU 타깃에 그리기 | `embedded graphics` | [Embedded Runtime](#embedded-runtime) |
| 모델 검사·변환, 장면 파일 입출력 | `assets` 또는 `scene_io` | [CPU 소비자](../examples/SdkConsumer/Cpu.cpp) · [Asset 로딩과 Scene 구성](#asset-로딩과-scene-구성) |
| 본·포즈·클립 평가 | `animation` | [Pose Blending Core](#pose-blending-core) |
| UI와 Scene·애니메이션 조작 | `viewer graphics` | [화면 UI](#화면-ui) |
| 장면 이벤트와 숫자 데이터 재생 | `plugins data_binding` | [정적 플러그인과 데이터 연결](#정적-플러그인과-데이터-연결) |
| 로봇 재생과 의상 검사 | `review_plugins` | [로봇·차량·의상 어댑터](#로봇차량의상-어댑터) |
| 로봇·차량 고정 시간 간격 시뮬레이션 | `robotics_plugin` 또는 `vehicle_plugin` | [동역학 연결](#로봇차량의상-어댑터) |
| 객체 선택과 상태별 동작 | `interaction behavior` | [선택에 반응하는 장면](#선택에-반응하는-장면) |
| 치수와 경로로 부품 생성 | `geometry` | [절차적 형상](#절차적-형상) |
| 센서 값과 공간 데이터 표현 | `visualization` | [데이터 시각화](#데이터-시각화) |
| 키프레임과 입력 기록 재생 | `timeline` | [시간 제어](#시간-제어) |
| 평면도·위경도·지도 타일 | `architecture gis` | [건축과 지도](#건축과-지도) |
| 변환한 IFC·STEP·IGES 읽기 | `exchange` | [IFC와 CAD 변환](#ifc와-cad-변환) |
| 도로망, 신호와 군중 이동 | `traffic crowd` | [교차로와 온도장](#교차로와-온도장) |
| 복셀과 해석 데이터 | `volume field` | [복셀과 물리량](#복셀과-물리량) |
| 공간 음향과 신호 분석 | `audio` | [공간 음향과 FFT](#공간-음향과-fft) |

코드에서 사용하는 모듈은 `minvex::<모듈명>`으로 연결합니다. `graphics`는 네이티브 그래픽 지원 여부를 확인하는 컴포넌트라 연결할 타깃이 없습니다. CPU 전용 SDK에서도 `viewer`와 `embedded`를 연결할 수 있지만 창이나 GPU가 필요한 호출은 `UnsupportedFeature`를 반환합니다. MSVC와 Ninja를 함께 쓰면 `find_package()` 다음의 `include`로 헤더 의존성 추적을 설정합니다.

`Minvex_CURRENT_DATA_DIR`에는 예제와 라이선스 고지, 전체 `sdk-manifest.json`이 있습니다. 매니페스트의 `components`에서 제공 모듈을, Windows의 `msvcToolset`에서 필요한 MSVC 주·부 버전을 확인하세요. `find_package()`가 컴파일러 불일치를 보고하면 호환 툴셋을 선택하거나 같은 릴리스의 SDK를 현재 컴파일러로 빌드하세요.

`Minvex_DATA_DIR`은 기본적으로 같은 디렉터리를 가리킵니다. 최소 버전으로 2.1.x를 지정하고 `project_profile`, `signals`, `rules`를 요청하지 않은 경우에는 2.1 예제용 매니페스트가 있는 `compat/2.1`을 가리킵니다. 이때 `Minvex_PLUGIN_COMPONENTS`와 장면 목록에는 2.1에서 사용할 수 있는 예제만 표시됩니다. 설치된 리소스에 직접 접근할 때는 `Minvex_CURRENT_DATA_DIR`을 사용하세요.

### 설치된 플러그인과 실행 예제

플러그인 예제에는 **Minvex 2.2.3 이상**이 필요합니다. 2.0 SDK에는 플러그인 컴포넌트가 없습니다. `Minvex_PLUGIN_COMPONENTS`가 비어 있으면 `MINVEX_BUILD_PLUGINS=ON`으로 빌드한 SDK를 선택하세요. 사용할 모듈은 `find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS ...)`로 요청합니다. 동역학 어댑터는 MuJoCo가 설치되어 있어야 합니다.

`sdk-manifest.json`의 `pluginCatalog`는 플러그인을 제외한 빌드에서는 `null`입니다. 카탈로그 형식 `version`과 C++ 콜백 `apiVersion`은 각각 1입니다. `modules`의 키 앞에 `minvex::`를 붙이면 링크할 타깃 이름이 됩니다. 각 항목의 `headers`는 include 경로이고 `settings`는 C++ 설정 타입 또는 생성 함수입니다. `schemas`는 `examples/SdkConsumer` 기준의 JSON Schema 목록입니다. 빈 배열이면 C++ 설정이나 해당 모듈의 입력 형식을 사용하세요. `capability`, `limits`, `check`에서 지원 기능, 제약, 예제의 판정 기준을 확인할 수 있습니다.

모듈의 `example`을 `examples`에서 찾으면 빌드 타깃별 소스와 인자가 나옵니다. `{data}`에는 `Minvex_DATA_DIR`, `{output}`에는 쓰기 가능한 결과 디렉터리를 사용하세요. SDK 루트에서 다음과 같이 실행하면 CTest가 경로를 대신 채웁니다. 예제는 설치본의 [건물 샘플](../examples/SdkConsumer/pavilion.ifc.json)을 읽으므로 IFC 원본을 직접 변환할 때만 외부 변환 도구가 필요합니다.

```sh
cmake -S share/minvex/examples/SdkConsumer -B build/consumer -DMinvex_DIR:PATH=lib/cmake/Minvex -DCMAKE_BUILD_TYPE=Release
cmake --build build/consumer --config Release
ctest --test-dir build/consumer -C Release -R "^plugins[.]" --output-on-failure
```

다중 구성 생성기에서 Release 전용 SDK를 사용하려면 `-DCMAKE_CONFIGURATION_TYPES=Release`로 구성하고 `cmake --build build --config Release`로 빌드합니다. [Windows 빌드 문제 해결](#windows-빌드-문제-해결)

공개 헤더 경로는 `<minvex/...>`, CMake 옵션 접두사는 `MINVEX_`, C++ 네임스페이스는 `lv`입니다. 패키지·타깃·헤더는 현재 이름을 사용하세요. 기존 Scene·Pose·Quality·Editor 설정 파일의 식별자는 계속 읽을 수 있고 저장 시 Minvex 식별자를 사용합니다.

### 플러그인 장면의 성능 측정

창을 표시할 수 있는 Windows x64 또는 macOS Apple Silicon arm64에서 네이티브 Release SDK와 Python 3.10 이상을 사용합니다. 플러그인과 Simulation을 포함해 빌드하세요. 아래 명령은 실행 파일이 `bin`에 있는 SDK 루트를 기준으로 합니다. 예제를 직접 빌드했다면 `bin` 대신 실행 파일이 있는 디렉터리를 지정하세요. 결과는 새 디렉터리에 저장합니다.

```sh
python share/minvex/benchmarks/Minvex/PluginScenes.py run bin measurements --repeats 3
python share/minvex/benchmarks/Minvex/PluginScenes.py verify measurements
```

장면 캡처와 각 뷰어의 `--exercise` 입력 검사를 마친 뒤 아래 순서로 측정합니다. 각 실행은 Low 1280×720, 목표 60 FPS입니다. 30프레임을 예열한 뒤 마지막 240개 제출 시점 사이의 239개 간격을 사용합니다. 한 장면만 측정하려면 실행 파일 뒤에 표의 옵션과 출력 경로를 붙이세요. 예를 들어 `minvex_site --benchmark site.json`으로 건물의 낮과 밤을 측정합니다.

| 장면 | 실행 파일과 옵션 | 측정 중 동작 |
|---|---|---|
| 랙 용량 | `minvex_rack --benchmark` | 조작 핸들을 켜고 2번과 3번 베이 사이를 2초 주기로 왕복하며 가동 상태 갱신 |
| 냉각 회로 | `minvex_geometry_viewer --benchmark` | 프레임당 1/15초씩 진행. 시뮬레이션 2초에 펌프 정지, 10초에 재가동, 15초에 32 kW로 전환 |
| 데이터센터 | `minvex_datacenter --benchmark` | 프레임당 1/60초씩 탐색해 4초의 온도 정점을 통과. 랙당 배기 점 336개 |
| 고밀도 배기 | `minvex_datacenter --cloud-benchmark` | 같은 기록을 재생하며 배기구 6곳에 점 65,536개를 나눠 표시 |
| 건물 에너지 | `minvex_site --benchmark` | 08시부터 프레임당 3분씩 발전·저장·소비와 조명 갱신 |
| 도시 교통 | `minvex_lab --benchmark` | 환승 지점을 내려다보며 프레임당 1/60초씩 차량과 보행자 이동 |
| 온도장 | `minvex_lab --benchmark-thermal` | 미리 계산한 복셀과 Z축 투영 표시 |
| 스마트 정류장 | `minvex_smart_stop --benchmark` | 경량 A에서 정류장 승하차와 온도 표시를 갱신합니다. 상세 D의 비교 측정은 `--look D`를 함께 지정하세요. |

`index.html`과 `results.json`은 장면 판정과 이미지를, `summary.csv`와 `summary.json`은 실행별 측정값을 제공합니다. 프로세스 상주 메모리, GPU 메모리, 엔진의 논리적 할당 추정치는 합산하지 마세요. GPU 수치는 Windows에서 DXGI 로컬 세그먼트 사용량, macOS에서 Metal 장치 할당량입니다. 관측할 수 없는 값은 비워 둡니다.

각 실행의 평균 FPS가 기준 이상이고 제출 간격 p95가 해당 프레임 예산 이내여야 그 기준을 충족합니다. 30 FPS와 60 FPS를 각각 판정합니다. 기본 명령은 성능 미달도 보고서로 남깁니다. `--require-baseline`을 붙이면 30 FPS 기준 미달 시 종료 코드 2를 반환합니다. 같은 SDK 버전과 반복 횟수로 측정한 두 결과 디렉터리를 한 기기에 모은 뒤 다음과 같이 대조합니다.

```sh
python share/minvex/benchmarks/Minvex/PluginScenes.py compare windows-results macos-results comparison.json
python share/minvex/benchmarks/Minvex/PluginScenes.py assess verdict.json windows-results macos-results --pair --repeats 3 --require-baseline
```

`assess`는 한 환경의 결과 또는 `--pair`로 지정한 Windows x64·macOS arm64 결과를 원본 측정 파일과 캡처까지 다시 대조합니다. `--version 2.2.3`과 `--repeats 3`으로 기대하는 SDK 버전과 반복 횟수를 지정할 수 있습니다. 결과 파일은 새 경로를 사용하세요.

| `status` | 의미 |
|---|---|
| `NOT_REQUESTED` | `assess verdict.json --not-requested`로 측정을 생략했다고 명시했습니다. |
| `MISSING` / `INVALID` | 결과가 빠졌거나 원본과 요약이 다르거나 플랫폼 구성이 잘못됐습니다. 종료 코드는 1입니다. |
| `BELOW_BASELINE` | 검증 가능한 측정값 중 하나 이상이 30 FPS 기준에 미달합니다. `--require-baseline`을 지정하면 종료 코드 2를 반환합니다. |
| `PASS` | 모든 측정이 30 FPS 기준을 충족합니다. 60 FPS 충족 여부는 `meets60Fps`로 확인하세요. |

`requested`는 측정 요청 여부, `required`는 30 FPS 기준의 필수 여부입니다. `executed`는 측정 파일이 있으면 참이며 일부 파일만 남은 경우도 포함합니다. 측정값을 검증할 수 없으면 두 FPS 판정은 `null`입니다. 장면의 동작 검사나 SDK 설치 성공만으로는 성능을 판정할 수 없습니다.

## 정적 플러그인과 데이터 연결

`MINVEX_BUILD_PLUGINS`의 기본값은 ON입니다. 설치 SDK의 `components`에 해당 모듈이 있어야 합니다. 앱에서 직접 등록하며 DLL 검색이나 런타임 코드 로드는 지원하지 않습니다. CPU 전용 SDK에서도 동작합니다.

```cmake
find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS plugins data_binding)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
target_link_libraries(my_viewer PRIVATE minvex::data_binding)
```

### 같은 앱에서 프로젝트 전환

[`ProjectProfile.h`](../include/minvex/ProjectProfile.h)의 `lv::ProjectSession`은 `minvex::project_profile`에 연결합니다. [설치 SDK 예제](../examples/SdkConsumer/ProjectProfiles.cpp)에서 `minvex_sdk_profiles <Profiles 폴더>`를 실행하면 [랙](../examples/SdkConsumer/Profiles/rack/minvex.profile.json), [전시관](../examples/SdkConsumer/Profiles/gallery/minvex.profile.json), [정류장](../examples/SdkConsumer/Profiles/stop/minvex.profile.json)을 차례로 엽니다. 대신 프로필 파일을 여러 개 지정하면 입력 순서대로 열고 첫 틱을 실행합니다. 전시관의 [건물 전력 계산](../examples/SdkConsumer/ProjectPower.h)은 앱이 직접 등록한 예입니다.

1. `lv::LoadProjectProfile(path)`은 `MinvexProjectProfile` v1을 읽어 `Result<ProjectProfile>`을 반환합니다. 실행 코드를 호출하지 않습니다. `scene.file`, `settings`, `input`은 프로필 폴더 안에 있는 파일을 가리켜야 합니다. 구분자는 `/`이며 절대 경로와 `..`를 거부합니다. 경로 한도는 UTF-8 4,096바이트입니다. 해당 파일 안의 추가 참조는 앱 로더가 검사합니다.
2. `lv::ProjectFactories`의 `Scenes`에 장면 생성 함수 또는 `LoadScene`에 파일 로더를 지정합니다. `Components[컴포넌트명][생성 함수명]`에 `(const lv::Scene&, const lv::ProjectInstance&) -> lv::Result<lv::Plugin>` 함수를 등록합니다. `session.Prepare(path, factories)`는 임시 장면에서 선언된 쓰기 대상과 의존성을 검사합니다. 빠진 선택 기능은 `Warnings()`에 표시하며 필수 기능이 의존하면 준비에 실패합니다.
3. 각 `Result`가 성공한 뒤에만 `Start()`로 전환하고 `Post(event)`와 `Tick(deltaSeconds)`으로 구동합니다. 준비나 시작에 실패하면 현재 장면과 등록이 유지됩니다. 시작한 콜백의 외부 부작용은 복원하지 않습니다. 틱 콜백 오류는 레지스트리를 정지시키며 `Inspect()`로 등록 상태를 확인할 수 있습니다. `Stop()`은 현재 장면과 준비한 후보를 모두 해제합니다.

선택 항목 `appearance`는 앱이 해석하는 외형 묶음 ID입니다. 지정할 때는 UTF-8 1~128바이트로 씁니다. 정류장 예제는 경량 외형 `"A"`를 지정합니다. 항목을 생략하면 `ProjectProfile::Appearance`가 빈 문자열이므로 앱의 기본 외형을 사용하세요. 프로필 로더는 ID만 읽으며 에셋 로드는 앱이 담당합니다.

세션의 생성·사용·소멸은 장면 소유 스레드에서 합니다. `World()`와 `Current()`가 반환한 포인터는 다음 전환 성공 또는 `Stop()`까지만 유효합니다. 콜백이 빌린 자원은 세션보다 오래 유지하세요. 오류는 `Error().SourcePath`, `Message`, `Hint`로 확인합니다.

### 시간과 단위가 있는 숫자 채널

[Signals.h](../include/minvex/Signals.h)의 `minvex::signals`는 파일과 센서, 앱에서 만든 숫자를 같은 `lv::Signal`로 받습니다. `Name`은 규칙이 찾는 채널명이고 `ObjectKey`는 값의 출처인 장면 키입니다. `SignalUnit`은 `Number`, `Watt`, `Kilowatt`, `Celsius`를 구별합니다. `Time`과 `Lifetime`은 음수가 아닌 초 단위이며 `now`와 같은 단조 시계를 사용합니다.

`ReadSignal(signal, unit, now)`과 `SumSignals(span, unit, now)`, `MaxSignal(span, unit, now)`은 `Result<Signal>`을 반환합니다. 입력 배열은 호출 중에만 참조합니다. W와 kW 사이에서만 단위가 바뀝니다. 호환되지 않는 단위, 비어 있는 집계 입력, 미래 표본, 유한하지 않은 값과 오버플로는 `InvalidArgument`입니다. `Lifetime`이 0이면 만료되지 않으며 양수이면 `now >= Time + Lifetime`에서 만료됩니다. 값이 0이어도 `State`가 `Valid`이면 유효합니다. 집계에 `Missing`이 있으면 결측, 그 외에 `Expired`가 있으면 만료입니다. 이때 집계 숫자는 사용하지 마세요. 최댓값이 같으면 첫 번째 입력의 채널명과 키를 반환합니다. 합계에 규칙을 연결할 때는 채널명을 지정합니다.

```cpp
#include <minvex/Rules.h>
#include <array>

lv::Result<lv::RuleDecision> update(lv::ThresholdRule& rule, double now, lv::PluginRegistry& registry) {
    const std::array channels{
        lv::Signal{"tempC", "rack", lv::SignalUnit::Celsius, 36.5, now, 3}
    };
    return rule.Evaluate(channels, now, &registry);
}

lv::ThresholdRule heat({{"tempC", lv::SignalUnit::Celsius, 36, 34}}, 2, "heat", "rack");
```

[Rules.h](../include/minvex/Rules.h)의 `minvex::rules`는 `signals`와 `plugins`를 함께 연결합니다. `ThresholdRule` 객체를 틱 사이에 유지하고 장면 소유 스레드에서 호출하세요. 모든 조건의 값이 `Enter` 이상인 상태가 지정한 시간만큼 이어지면 `Warning`입니다. 하나라도 `Release` 이하로 내려가면 `Normal`입니다. 두 기준이 같으면 같은 값에서 경고가 우선합니다. 결측·만료 시 `Unknown`으로 전환하고 유지 시간을 지웁니다. `Reset()`은 시각과 상태를 초기화합니다.

`Evaluate`는 `State`, `Changed`, `Reason`과 판정을 막거나 해제를 일으킨 `Channel`을 돌려줍니다. 같은 이름의 입력이 여럿이거나 시각이 역행하거나 해제 기준이 진입 기준보다 높으면 `InvalidArgument`입니다. 선택 인자로 실행 중인 레지스트리를 주면 상태가 바뀔 때만 `Post`합니다. `PluginEvent::Value`는 판정 불가 −1, 정상 0, 경고 1입니다. 틱 안에서 게시한 이벤트는 다음 틱으로 넘어갑니다. 게시 실패 시 이전 판정이 유지됩니다.

### 플러그인 JSON 설정 검증

설치본의 `share/minvex/examples/SdkConsumer`에는 JSON Schema Draft 2020-12 문서가 있습니다. 설치한 모듈에서 사용하는 파일은 `sdk-manifest.json`의 `pluginCatalog.modules` 아래 각 모듈의 `schemas` 목록으로 확인합니다.

| 스키마 | C++ 로더 | 파일 상한 | 주요 한도 |
|---|---|---|---|
| [ProjectProfile](../examples/SdkConsumer/ProjectProfile.schema.json) | `lv::LoadProjectProfile` | 1 MiB | 인스턴스 128개, 필수·선택 컴포넌트 각 128개, 인스턴스당 의존 ID 127개, 전체 쓰기 대상 4,096개, 이름·키 128바이트 |
| [DataBindings](../examples/SdkConsumer/DataBindings.schema.json) | `lv::LoadDataBindings` | 4 MiB | 바인딩 4,096개, 채널·객체 키 128바이트 |
| [Behavior](../examples/SdkConsumer/Behavior.schema.json) | `lv::LoadBehaviorScript` | 1 MiB | 단계 256개, 단계당 동작 64개, 이름·키 128바이트, 문구 16,384바이트 |
| [Measurements](../examples/SdkConsumer/Measurements.schema.json) | `lv::LoadMeasurements` | 4 MiB | 측정 1,024개, 라벨 1,024바이트 |
| [TimelineInputs](../examples/SdkConsumer/TimelineInputs.schema.json) | `lv::LoadTimelineInputs` | 4 MiB | 입력 4,096개, 이름·객체 키 128바이트 |
| [Exchange](../examples/SdkConsumer/Exchange.schema.json) | `lv::LoadExchange` | 64 MiB | 노드 4,096개, 단위·종류 128바이트, 노드 이름 1,024바이트 |
| [Field](../examples/SdkConsumer/Field.schema.json) | `lv::LoadField` | 32 MiB | 축마다 1~512칸, 표본 4,194,304개 |

`maxLength`는 유니코드 문자 수를 셉니다. 표준 검사기는 Minvex의 두 확장 키를 무시할 수 있으므로 다음 조건도 확인하세요.

- `x-minvex-maxFileBytes`는 공백과 이스케이프 표기를 포함한 원본 파일의 바이트 수 상한입니다.
- `x-minvex-maxUtf8Bytes`는 JSON 문자열을 해석한 뒤 UTF-8로 인코딩한 바이트 수 상한입니다. ASCII 125자와 `한`은 128바이트입니다. ASCII 한 글자를 더 붙이면 127자여도 129바이트이므로 거부됩니다.

최종 판정은 해당 로더의 `Result`로 확인하세요. 버전은 정수 토큰 `1`로 씁니다. `1.0`, 중복 필드, 중복 기록 대상, 연결되지 않은 단계, 잘못된 도형·시간 순서·표본 수 등은 스키마 검사를 통과해도 `InvalidData`가 될 수 있습니다. 실행 환경의 동작 지원 여부는 별도로 검사합니다. Editor에서는 설정 검증과 등록이 모두 성공해야 기존 등록이 교체됩니다.

### Editor와 Python 및 Web에서 플러그인 사용

네이티브 SDK에 포함된 플러그인 목록과 각 실행 환경의 빌드 설정은 독립적입니다. Python 휠과 WebAssembly 모듈은 별도로 빌드하거나 설치하세요.

| 환경 | 필요한 설정과 지원 범위 |
|---|---|
| CPython 3.12 | `minvex.graphics_available`로 창을 열 수 있는 빌드인지 확인합니다. CPU 전용 빌드에서도 모델과 장면 데이터를 처리하며 플러그인은 `minvex.plugins_available`로 따로 확인합니다. |
| WebGL2 | `viewer.pluginsAvailable`이 거짓이면 플러그인 시작은 `UnsupportedFeature`를 반환합니다. 모델 열기와 렌더링은 계속 사용할 수 있습니다. |
| Node.js 24 | [실시간 입력 예제](../examples/SdkConsumer/LiveData.mjs)는 HTTP·WebSocket·MQTT를 통해 받은 표본을 C++ 재생 예제에 전달합니다. |
| IFC·STEP·IGES | [오프라인 변환](#ifc와-cad-변환) 후 `exchange`로 JSON을 읽습니다. 변환 라이브러리는 원본을 처리하는 환경에만 필요합니다. |

세 환경 모두 `data_binding`의 JSON 기록 재생과 `behavior`의 `move`, `show`, `camera`, `play`를 지원합니다. `text`는 C++에서 `UiCanvas`를 연결해야 합니다. Editor·Python·Web은 이 동작이 포함된 스크립트를 등록할 때 `UnsupportedFeature`와 모듈명, 인스턴스 ID, 단계 ID, 사유를 반환합니다. 기존 등록과 장면은 유지됩니다. 정적 C++ 콜백 작성, 모듈 간 의존성 지정, 로봇·차량·의상 어댑터 등록은 C++ SDK에서 합니다.

**공통 랙 예제**에서는 객체 두 개에 `rack`과 `warning` 키를 지정합니다. [바인딩](../examples/SdkConsumer/rack.bindings.json)과 [표본](../examples/SdkConsumer/rack.json)을 재생 모듈에, [장면 동작](../examples/SdkConsumer/rack.scene.behavior.json)을 동작 모듈에 등록합니다. 0초에는 Y축 배율 1과 경고 숨김, 1초에는 배율 2.5와 경고 표시가 적용됩니다. `pick` 이벤트에 객체 키 `rack`과 값 1을 전달하면 카메라가 랙을 향합니다.

**Editor**에서 `Window → Plugins`를 엽니다. 목록에는 현재 Editor에서 등록한 인스턴스가 표시됩니다.

1. Hierarchy에서 객체를 선택하고 패널의 `User key`를 `target`으로 지정한 뒤 `Assign to selection`을 누릅니다. `EditorDocument::SetUserKey(object, key)`의 키는 장면 안에서 고유하며 128바이트 이내입니다. 빈 문자열로 해제할 수 있습니다.
2. `Data binding`과 `Behavior script`를 펼쳐 인스턴스 ID와 JSON을 편집합니다. `Open...`으로 바인딩, 표본 배열, 동작 문서를 각각 불러올 수 있습니다. `Register enabled modules`는 선택한 모듈을 함께 검증합니다. 실패하면 기존 등록은 유지됩니다. 두 항목을 모두 해제하고 등록하면 목록을 비웁니다.
3. 기본 설정에서 `Seconds`를 1로 두고 `Event`를 비운 채 `Apply once`를 누르면 대상의 Y축 배율이 2가 됩니다. `Event`에 `hide` 또는 `show`를 넣고 `Object key`를 `target`으로 두면 표시 상태도 바뀝니다. 적용할 때마다 시각 0에서 시작해 한 번 갱신한 뒤 정지합니다. 한 번의 실행 취소로 적용 전 장면을 복원합니다. 실행에 실패해도 변경을 되돌립니다.
4. 장면에는 키와 적용 결과가 저장됩니다. 바인딩·표본·동작 JSON은 각각 `Save as...`로 저장하고, 경로가 정해진 파일은 `Save`로 갱신합니다. 등록 전에도 JSON 문법과 크기 제한을 만족하면 저장할 수 있습니다. 변경한 설정을 적용하려면 다시 등록하세요. 등록해도 미저장 파일에는 `Unsaved`가 표시됩니다.
5. 프로젝트 폴더에 설정을 보존하려면 개별 JSON을 프로젝트 안에 저장한 뒤 `Save project plugin settings`를 누릅니다. Editor는 루트의 `minvex.plugins.json`에 ID와 활성 여부, JSON의 상대 경로를 기록합니다. 수정하지 않은 내장 예제는 별도 파일이 필요 없습니다. 외부 파일은 프로젝트 안에 사본을 저장하세요.
6. 폴더를 옮길 때 `assets`, `scenes`, 플러그인 설정과 참조한 JSON을 함께 옮기세요. `scenes`의 장면을 열면 설정을 불러옵니다. 누락되었거나 읽을 수 없는 파일은 해당 모듈에서 `Reconnect...`로 연결하고 프로젝트 설정을 다시 저장하세요. 동작을 실행하려면 설정을 확인한 뒤 `Register enabled modules`와 `Apply once`를 선택합니다.

`Open...`은 교체할 JSON의 변경만 확인합니다. 장면이나 프로젝트를 바꾸거나 Editor를 종료할 때는 비활성 모듈을 포함한 모든 미저장 JSON을 확인합니다.

- `Save`는 나열된 파일을 순서대로 저장합니다. 도중에 실패하거나 취소하면 전환과 종료를 중단하고 이미 저장한 파일과 남은 초안을 유지합니다.
- `Discard`를 선택해도 새 파일을 열지 못하면 초안과 기존 등록을 유지합니다. 장면을 교체하면 등록을 해제하고 각 입력을 마지막으로 열거나 저장한 값으로 복원합니다. 둘 다 없으면 기본값을 사용합니다.
- `Cancel`은 초안을 그대로 두고 요청한 작업을 중단합니다.

**Python과 Web**에서는 아래 API를 소유 스레드에서 호출합니다. 설정과 표본은 UTF-8 JSON 문자열로 전달합니다. `MINVEX_BUILD_PLUGINS=OFF`로 빌드하면 Editor 패널과 Python의 등록·실행 API가 제외되고 Web 등록·실행 요청은 `UnsupportedFeature`를 반환합니다.

| 기능 | Python | Web |
|---|---|---|
| 빌드 지원 여부 | `minvex.plugins_available` | `viewer.pluginsAvailable` |
| 대상 키 | `obj.user_key = "target"` | `obj.setUserKey('target')`, `obj.info.userKey` |
| 등록 목록 복사 | `scene.plugins` | `viewer.plugins` |
| 데이터 재생 등록 | `scene.register_replay(id, bindings_json, samples_json)` | `viewer.registerReplay(id, bindings, samples)` |
| 동작 등록 | `scene.register_behavior(id, script_json)` | `viewer.registerBehavior(id, script)` |
| 시작 | `scene.start_plugins()` | `viewer.startPlugins()` |
| 이벤트 대기열에 추가 | `scene.post_plugin_event(name, object_key="", value=0)` | `viewer.postPluginEvent(name, key = '', value = 0)` |
| 시간 진행 | `scene.tick_plugins(seconds)` | `viewer.tickPlugins(seconds)` |
| 정지 후 등록 해제 | `scene.stop_plugins()`, `scene.clear_plugins()` | `viewer.stopPlugins()`, `viewer.clearPlugins()` |

렌더링과 플러그인 시간 진행은 독립적입니다. 호출자가 초 단위로 시간을 전달합니다. 이벤트는 다음 갱신에서 처리됩니다. 등록 목록의 각 항목은 `id`, `module`, `dependencies`, `active`와 API 버전(`api_version` 또는 `apiVersion`)을 제공합니다. 콜백 실패 시 실행이 정지하고 앞서 성공한 장면 변경은 남을 수 있습니다. Python에서 `scene.load()`가 성공하거나 뷰어가 닫히면 등록이 해제됩니다.

아래 Python 예제는 `examples/SdkConsumer`가 있는 폴더에서 실행합니다. 설치본에서는 `share/minvex`가 기준 폴더입니다.

```python
from pathlib import Path
import minvex as mvx

def read(name):
    return (Path("examples/SdkConsumer") / name).read_text(encoding="utf-8")

with mvx.Viewer() as viewer:
    scene = viewer.scene
    rack, warning = scene.create_object("Rack"), scene.create_object("Warning")
    rack.user_key, warning.user_key = "rack", "warning"
    scene.register_replay("sensors", read("rack.bindings.json"), read("rack.json"))
    scene.register_behavior("layout", read("rack.scene.behavior.json"))
    scene.start_plugins()
    scene.post_plugin_event("pick", "rack", 1)
    scene.tick_plugins(1)
    assert rack.transform.scale.y == 2.5 and warning.visible
    scene.stop_plugins()
    scene.clear_plugins()
```

Web 예제는 생성된 `viewer`와 `viewer.loadModel()`로 얻은 `obj`를 사용합니다.

```js
obj.setUserKey('target');
viewer.registerBehavior('visibility', JSON.stringify({
  format: 'MinvexBehavior', version: 1,
  steps: [{id: 'hide', event: 'hide', object: 'target',
           actions: [{kind: 'show', object: 'target', visible: false}]}]
}));
viewer.startPlugins();
viewer.postPluginEvent('hide', 'target');
viewer.tickPlugins(0);
viewer.render();
viewer.stopPlugins();
viewer.clearPlugins();
```

**C++**에서 `PluginRegistry::Inspect() const`는 등록 순서로 복사한 `Result<std::vector<PluginInfo>>`를 반환합니다. `Id`, `Module`, `ApiVersion`, `Dependencies`, `Active`는 레지스트리가 바뀐 뒤에도 복사 시점의 값을 유지합니다. `Plugin::Module`은 최대 128바이트의 선택적 모듈명입니다. 비워 두면 출처를 지정하지 않습니다. `Clear()`는 정지 상태에서만 등록과 콜백을 해제하며 실행 중에는 `InvalidState`를 반환합니다. 정적 라이브러리와 앱은 같은 버전의 공개 헤더로 함께 빌드하세요.

`lv::ParseDataReplay(id, bindings, recording)`은 `MinvexDataBindings` v1 문서와 JSON 표본 배열을 각각 최대 4 MiB까지 받습니다. `lv::ParseBehaviorScript(id, json, ui)`는 `MinvexBehavior` v1 문서를 최대 1 MiB까지 받습니다. 두 함수는 입력 문자열을 보관하지 않고 `Result<Plugin>`을 반환합니다. 잘못된 JSON과 중복 필드는 `InvalidData`입니다. 선택적 `UiCanvas*`를 전달하면 플러그인보다 오래 유지하세요.

### 로봇·차량·의상 어댑터

[ReviewPlugins.h](../include/minvex/ReviewPlugins.h)는 로봇 기록 재생과 의상 검사를 [PluginRegistry](../include/minvex/Plugin.h)에 연결합니다. `MINVEX_BUILD_PLUGINS=ON`인 CPU와 네이티브 SDK에서 사용할 수 있습니다. 기존 C++20 타깃에 다음과 같이 연결하세요.

```cmake
find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS review_plugins)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
target_link_libraries(my_app PRIVATE minvex::review_plugins)
```

```cpp
#include <minvex/ReviewPlugins.h>
#include <stdexcept>

lv::FitReview Review(lv::Scene& scene) {
    lv::FitReview report;
    lv::PluginRegistry registry(scene);
    auto require = [](lv::Result<void> result) {
        if (!result) throw std::runtime_error(result.Error().Message);
    };
    require(registry.Register(lv::MakeFitReviewPlugin("fit", {"top", "bottom"},
        [&](const lv::FitReview& r) { report = r; })));
    require(registry.Start());
    require(registry.Tick(0));
    require(registry.Stop());
    return report;
}
```

`top`과 `bottom`은 같은 인물에 착용한 의상 객체의 사용자 키입니다. 이벤트는 `registry.Post({"review", "fit", 0})`처럼 `ObjectKey`에 어댑터 ID를 지정합니다. `Post`의 결과를 확인한 뒤 다음 `Tick`으로 반영하세요. 콜백에 전달한 참조는 호출 중에만 사용하고, 결과가 필요하면 값을 복사하세요.

| 생성 함수 | 동작과 이벤트 |
|---|---|
| `MakeRobotReplayPlugin` | 기록을 소유합니다. 시작할 때 장면 키를 다시 연결하고 0초로 이동합니다. `seek`는 초 단위로 이동하며 해당 틱의 자동 진행을 대체합니다. `pause`는 1이면 정지, 0이면 재생입니다. 관찰 콜백은 틱마다 현재 관절·센서 상태를 읽을 수 있습니다. |
| `MakeFitReviewPlugin` | 의상 키 1~8개와 관찰 콜백을 받습니다. 첫 틱과 `review` 이벤트를 받은 틱에 한 번씩 객체를 다시 찾아 `ReviewOutfit`을 실행합니다. 기본 허용 간격은 0.001 m입니다. 키가 사라지면 `InvalidHandle`을 반환합니다. |

[DynamicsPlugins.h](../include/minvex/DynamicsPlugins.h)는 MuJoCo 4.1.0을 설치한 동역학 SDK용입니다. 로봇은 `MINVEX_BUILD_ROBOTICS=ON` 또는 `MINVEX_BUILD_VEHICLES=ON`, 차량은 `MINVEX_BUILD_VEHICLES=ON`으로 빌드합니다. 소비자는 `MINVEX_MUJOCO_ROOT`를 지정하고 해당 컴포넌트를 요청한 뒤 Windows에서 `minvex_copy_mujoco_runtime(my_app)`을 호출하세요.

- `minvex::robotics_plugin`의 `MakeRobotSimulationPlugin`에 `RobotSimulation&`을 넘깁니다. 예를 들어 `{"control.yaw_drive", "arm", 0.85}`는 ID가 `arm`인 인스턴스의 해당 액추에이터 첫 입력을 설정합니다. 단위와 범위는 모델의 제어 정의를 따릅니다.
- `minvex::vehicle_plugin`의 `MakeVehicleSimulationPlugin`은 `VehicleSimulation&`을 받습니다. 입력은 `throttle`·`steering` 각각 −1~1, `brake` 0~1입니다. 첫 입력에서 생략한 항목은 0이며 이후에는 직전 값을 유지합니다.
- 두 어댑터는 앱의 시뮬레이션을 빌립니다. 레지스트리가 소멸할 때까지 해당 객체를 이동하거나 제거하지 마세요. 한 인스턴스를 한 어댑터에서만 진행하고 앱에서 중복으로 `Step`을 호출하지 마세요. 관찰 콜백은 장면과 시뮬레이션의 읽기 전용 상태를 받아 장면 객체를 갱신할 수 있습니다.
- 모델의 고정 시간 간격에 못 미친 시간은 다음 틱으로 이월합니다. 한 틱에서 10,000단계를 초과하면 `InvalidArgument`입니다. `pause`는 1 또는 0으로 정지·재개하며 정지 중 시간은 누적하지 않습니다. `reset`은 시뮬레이션과 잔여 시간을 초기화하고 해당 틱의 진행을 건너뜁니다. 레지스트리를 재시작하면 잔여 시간과 정지 상태만 초기화하며 기존 시뮬레이션은 유지합니다.

어댑터 오류가 발생하면 레지스트리의 종료 규칙을 따릅니다. 이미 적용한 제어 입력과 장면 변경은 유지됩니다. [독립 실행 예제](../examples/SdkConsumer/Adapters.cpp)는 `minvex_sdk_adapters <examples/assets 경로>`로 실행합니다. 기록의 두 채널을 예제 리그의 Hip·Tip에 연결하고, 동역학 모듈을 사용할 수 있으면 로봇 작업대와 자동차·오토바이도 실행합니다.

### 기록으로 장면 갱신하기

[C++ 예제](../examples/SdkConsumer/DataReplay.cpp)는 [매핑](../examples/SdkConsumer/rack.bindings.json)에서 전력 W에 0.001을 곱해 `rack`의 로컬 Y 배율로 사용합니다. 온도가 30°C 이상이면 `warning`을 표시합니다. 두 객체는 값 확인용이며 창을 열지 않습니다. 설치 SDK 루트에서 다음과 같이 실행합니다. Windows 실행 파일에는 `.exe`를 붙이세요.

```sh
cmake -S share/minvex/examples/SdkConsumer -B replay-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$PWD"
cmake --build replay-build --target minvex_sdk_replay
./replay-build/minvex_sdk_replay share/minvex/examples/SdkConsumer
```

- [Plugin.h](../include/minvex/Plugin.h)의 `lv::PluginRegistry`는 Scene 참조와 등록한 콜백을 보관합니다. Scene과 캡처한 참조 대상은 레지스트리보다 오래 유지하세요. 생성·사용·소멸은 Scene 소유 스레드에서 합니다. 다른 스레드의 메서드 호출은 `WrongThread`입니다.
- 정지 상태에서 `Register`로 최대 128개를 추가합니다. `Plugin::Id`는 고유하며 API 버전은 1입니다. `Start`는 의존성 누락과 순환을 먼저 검사합니다. 실행 가능한 항목 중 등록 순서가 빠른 것부터 시작하고 같은 순서로 갱신합니다. `OnStart` 실패 시 해당 콜백은 자신의 작업을 정리해야 합니다. 성공한 항목은 역순으로 종료됩니다.
- `Post({name, objectKey, value})`는 유한한 숫자와 함께 이벤트를 보냅니다. ID·이벤트 이름과 선택적 키는 각각 128바이트 이내이며 NUL은 허용하지 않습니다. `Tick(deltaSeconds)`는 유한한 0 이상의 초를 받습니다. 모든 `OnTick`이 같은 입력 순서로 최대 1,024개를 읽습니다. `Events`는 콜백 안에서만 유효합니다. 시작 후 첫 틱에는 `FirstTick`이 참입니다. 틱 중 게시한 이벤트는 다음 틱에 전달합니다. 큐가 가득 차면 `InsufficientResource`를 반환합니다.
- 콜백에서 실행을 재진입하면 `InvalidState`, 예외를 던지면 `CallbackFailure`입니다. 틱 실패, 명시적 `Stop`, 실행 중 소멸은 대기 이벤트를 비우고 모든 활성 항목의 `OnStop`을 역순으로 호출합니다. 시작·갱신 오류가 우선하며 명시적 종료에서는 첫 종료 오류를 반환합니다. 앞선 콜백이 바꾼 Scene은 자동 복원되지 않습니다.
- [Properties.h](../include/minvex/Properties.h)의 `ApplyProperties`는 매번 사용자 키로 대상을 찾습니다. 한 번에 최대 4,096개를 검사한 뒤 반영합니다. 위치·배율은 로컬 축별 값이며 회전은 한 축 기준 절대 라디안입니다. 같은 대상의 회전 여러 개나 같은 필드에 중복 쓰기는 거부합니다. 표시는 0 또는 1, 재질 RGB는 0~1입니다. 재질 인덱스는 0부터 시작하고 RGB 외에는 0입니다. 없는 키는 `InvalidHandle`, 잘못된 값은 `InvalidArgument`입니다.

### 데이터 파일과 실시간 입력

[DataBinding.h](../include/minvex/DataBinding.h)의 `LoadDataBindings`와 `SaveDataBindings`는 [매핑 스키마](../examples/SdkConsumer/DataBindings.schema.json)의 `MinvexDataBindings` 버전 1을 사용합니다. 매핑은 1~4,096개입니다. `ApplyDataBindings`는 각 채널에 `value * scale + offset`을 적용하고 `threshold`가 있으면 이상일 때 1, 미만일 때 0으로 변환합니다. 채널과 객체 키는 비어 있지 않은 UTF-8 문자열로 각각 최대 128바이트입니다. 채널 이름 `time`은 예약어입니다.

`LoadDataRecording`은 [CSV](../examples/SdkConsumer/rack.csv)의 첫 열 또는 [JSON 객체 배열](../examples/SdkConsumer/rack.json)의 `time`을 초로 읽습니다. 확장자는 대소문자를 구분하지 않습니다. CSV는 헤더가 필요하고 따옴표·숫자 주변 공백을 지원하지 않습니다. 시각은 0부터 엄격히 증가해야 합니다. 모든 행에서 같은 1~64개 채널과 유한한 숫자를 사용하세요. 파일당 4 MiB, 기록당 65,536행과 시각을 제외한 524,288개 값이 한도입니다. 잘못된 데이터는 `InvalidData`, 파일 입출력 실패는 `SceneIo`로 보고합니다.

`MakeDataReplay`는 매핑과 기록을 소유하는 플러그인을 만듭니다. 시작 시 첫 행을 적용합니다. 이후 직전 표본을 유지하고 마지막에서 정지합니다. `Post({"seek","power",1.0})` 후 다음 틱에는 경과 시간 대신 ID가 `power`인 재생기의 절대 시각을 1초로 설정합니다. 여러 요청 중 마지막 것을 사용하고 범위 밖은 양 끝으로 제한합니다.

실시간 입력은 `ParseDataSample`로 16 KiB 이하의 JSON 객체 하나를 읽습니다. 작업 스레드는 `DataInbox::Open`이 반환한 세션 번호와 단조 증가 시각으로 `Push`합니다. Scene 스레드에서는 같은 시계로 `Drain(session, now, maxAge)`을 호출하고 반환된 표본에 `ApplyDataBindings`를 적용합니다. 미래 표본은 보관합니다. 256개를 넘으면 가장 오래된 항목을 버립니다. `Dropped`와 `Expired`가 각각 초과 및 만료 개수를 나타냅니다. `Close` 또는 새 `Open`은 기존 큐를 비우고 이전 세션의 입력을 거부합니다. 모든 작업 스레드를 종료한 뒤 큐를 소멸하세요.

선택 예제 [LiveData.mjs](../examples/SdkConsumer/LiveData.mjs)는 Node.js 24로 HTTP GET, WebSocket 텍스트 또는 MQTT 3.1.1 단일 토픽의 QoS 0 메시지를 받습니다. 인증이 필요 없는 주소를 사용합니다. 각 메시지는 `{"time":0,"powerW":1000,"tempC":20}`과 같은 한 표본입니다. 같은 연결에서 시각을 늘려 보내세요. 연결을 다시 맺으면 빈 줄로 새 세션을 시작합니다. 연속 실패 시 최대 다섯 번 재시도합니다.

```sh
node share/minvex/examples/SdkConsumer/LiveData.mjs http://127.0.0.1:8080/rack | ./replay-build/minvex_sdk_replay share/minvex/examples/SdkConsumer --stdin
```

### 선택에 반응하는 장면

[선택 예제](../examples/SdkConsumer/Selection.cpp)의 설치 빌드 타깃은 `minvex_sdk_selection`입니다. 앱은 `minvex::interaction`과 `minvex::behavior`를 연결합니다. 두 컴포넌트는 각각 `minvex::plugins`를 포함합니다.

1. [Interaction.h](../include/minvex/Interaction.h)의 `SceneSelection`에 수명이 더 긴 Scene을 전달합니다. Scene 소유 스레드에서 `Pick(ray, mode, uiConsumed)`으로 가장 가까운 표면을 선택합니다. UI가 입력을 소비했다면 선택과 이벤트를 건너뜁니다. 잘못된 광선이나 모드는 `std::invalid_argument`를 던집니다.
2. `Replace`는 선택을 교체하고 빈 공간에서는 비우며 `clear` 이벤트를 반환합니다. `Add`는 추가하고 `Toggle`은 선택을 반전합니다. 표면을 맞히면 `pick` 이벤트에 사용자 키와 선택 여부 1 또는 0을 담습니다. 키가 없는 객체는 빈 문자열입니다. `Objects()`는 삭제된 항목을 제거한 뒤 다음 조작 전까지 유효한 ID 목록을 빌려줍니다.
3. `Pick`이 돌려준 이벤트를 `PluginRegistry::Post`로 전달합니다. [Behavior.h](../include/minvex/Behavior.h)의 `MakeEventBehavior`는 첫 상태에서 시작하며 상태 최대 256개, 상태별 전이 최대 256개와 진입 시 속성 변경 최대 4,096개를 허용합니다. 상태 이름은 고유하고 참조하는 상태가 있어야 합니다. 이벤트 순서와 전이 선언 순서로 이름·객체 키·양 끝을 포함한 값 범위를 대조해 한 틱에 한 번만 전이합니다. 조건의 빈 키는 모든 객체에 일치합니다. 진입할 때 `ApplyProperties`가 실패하면 해당 변경을 반영하지 않고 레지스트리가 종료됩니다.

### 서버 랙 배치

[네이티브 예제](../examples/QuickStart/Rack.cpp)는 `minvex::viewer`, `minvex::behavior`, `minvex::interaction`을 연결합니다. 추가 예제 빌드에서 `minvex_rack`을 선택하고 실행 파일 옆의 [rack.behavior.json](../examples/SdkConsumer/rack.behavior.json)을 함께 배포하세요. 랙을 선택하면 카메라와 안내 문구가 바뀌고 0.75초 뒤 드래그 안내가 나타납니다.

`P`로 최대 부하를 유지하고 `1`·`2`·`3`을 차례로 눌러 서버 10대 중 몇 대가 켜지는지 비교하세요. [용량 계산](../examples/QuickStart/RackScene.h)은 블레이드 1대당 800 W를 배정하며 각 베이의 전력과 방열 용량 중 작은 쪽을 적용합니다. 1번은 전력 한도로 5대, 2번은 냉각 한도로 7대, 3번은 10대가 가동됩니다. 3번에서 `F`로 두 전원 중 하나를 끊으면 공급 용량이 9.6 kW에서 4.8 kW로 줄어 6대만 켜집니다. 바닥의 빨강·주황·청록은 각각 전력 제한·냉각 제한·요청량 전부 수용을 나타냅니다. 예제는 두 전원이 같은 용량을 공급하고 각 서버가 일정한 전력을 쓴다고 가정합니다.

| 입력 | 동작 |
|---|---|
| `1` / `2` / `3` | 왼쪽 / 중앙 / 오른쪽 베이에 맞춰 배치 |
| `P` / `F` | 12초 주기 부하와 최대 부하 전환 / 전원 한 회선 차단·복구 |
| 랙 클릭 후 색상 축 드래그 | 이동 거리와 연결 가능 여부 확인. X·Z가 각각 베이 중심에서 7.5 cm 이내이고 바닥 높이, 원래 방향과 크기를 유지해야 연결됩니다. 조건을 벗어나면 놓을 때 이전 배치로 돌아갑니다. |
| `W` / `E` / `R` | 이동 / 회전 / 크기 조절 미리 보기 |
| 드래그 중 `Shift` | 0.1 m / 15° / 시작 크기의 10% 단위로 변경 |
| `Esc` / `Z` / `Y` / `Home` | 드래그 취소(대기 중 종료) / 배치 취소 / 다시 실행 / 배치·부하·전원 초기화 |

**JSON 동작.** `LoadBehaviorScript("layout", path, &ui)`의 반환값을 확인하고 `PluginRegistry::Register`에 전달합니다. [스키마](../examples/SdkConsumer/Behavior.schema.json)의 `MinvexBehavior` v1 파일 한도는 1 MiB입니다. 레지스트리는 실행 계획을 소유하고 선택적으로 받은 `UiCanvas`는 빌립니다. 캔버스를 레지스트리보다 오래 유지하고 Scene 소유 스레드에서 사용하세요.

`LoadBehaviorScript`와 `ParseBehaviorScript`의 세 번째 인자에는 `UiCanvas*` 또는 `lv::BehaviorHost`를 전달할 수 있습니다. `BehaviorHost`의 `Move`, `Show`, `Camera`, `Play`는 기본값이 `true`이며 `Ui`는 기본값이 `nullptr`입니다. 예를 들어 `lv::ParseBehaviorScript("layout", json, lv::BehaviorHost{.Camera = false})`는 카메라 제어를 허용하지 않습니다. `text`에는 유효한 `Ui`가 필요합니다.

문서 검증 후 이벤트와 지연 단계를 포함해 선언 순서로 지원 여부를 검사합니다. 첫 미지원 동작에서 `UnsupportedFeature`를 반환하며 파일로 읽은 경우 `SourcePath`도 제공합니다. 객체 키, 클립, UI 바인딩은 실제 동작 시점에 확인합니다. 실행 중 오류가 발생하면 레지스트리는 정지하고 앞선 콜백의 변경은 유지됩니다. Editor의 `Apply once`는 편집 단위 전체를 복원합니다.

- `steps`는 1~256개입니다. 각 고유 `id`에 `at`(시작 후 초) 또는 `event`를 지정하거나 다른 단계의 `next`로 연결합니다. `after`는 트리거 또는 직전 단계 이후 추가 대기 시간입니다. 이름과 키는 UTF-8 1~128바이트입니다. 음수 시간, 순환, 없는 단계, 도달할 수 없는 단계는 거부합니다.
- `pick`은 선택 결과를 전달합니다. 접근 거리, 충돌, 값 변경은 앱이 `Post({"approach","rack",distance})`, `Post({"collision","rack",1})`, `Post({"value","rack",temperature})`처럼 전달합니다. 이벤트 이름은 앱에서 정합니다. `object`는 키 필터, `min`과 `max`는 양 끝을 포함한 조건입니다. 한 단계에 같은 틱의 이벤트 여러 개가 일치하면 한 번 실행합니다.
- 첫 `Tick`부터 시간을 진행합니다. 틱 시작 시점에 이벤트를 받아 해당 틱 끝까지 예정된 단계를 시간순으로 처리합니다. 대기 한도는 1,024단계입니다. 단계당 1~64개의 `actions`에 `move`(로컬 위치), `show`(표시), `camera`(월드 위치와 목표), `play`(0부터 시작하는 클립 재생), `text`(UI 바인딩 키로 런타임 문구 설정)를 씁니다. 텍스트는 최대 16,384바이트입니다. 동작은 지정한 시각에 적용되며 프레임 사이 보간과 애니메이션 진행은 호스트가 담당합니다.
- 같은 실행 시각(허용 오차 1 ns)의 동작들은 대상을 먼저 확인합니다. 한 단계나 지연 없는 연결에서 동일 속성을 두 번 쓰면 로드 시, 다른 트리거끼리 충돌하면 해당 묶음 적용 전에 `InvalidData`를 반환합니다. 이전 시점의 변경은 유지됩니다. 파일 오류는 `SceneIo`이며 존재하지 않는 객체나 UI는 실행 중 `InvalidHandle`입니다.

**배치와 실행 취소.** [TransformGizmo.h](../include/minvex/TransformGizmo.h)의 `GizmoHandles`는 세 축의 월드 시작점과 끝점을 반환합니다. 앱이 이를 화면에 투영하고 드래그한 양을 전달합니다. `TransformGizmo`는 Scene을 빌리며 한 번에 한 객체를 조작합니다.

```cpp
lv::TransformGizmo tool(scene);
tool.Begin(rackId, lv::GizmoMode::Translate, lv::GizmoAxis::X);
tool.Drag(1.47f, 0.1f);
tool.Commit();
tool.Undo();
tool.Redo();
```

`Drag`는 시작 자세 기준의 누적 변화량을 받습니다. 이동은 월드 축 거리, 회전은 로컬 축 라디안, 크기는 로컬 배율의 상대 변화량이며 0.5는 1.5배입니다. 두 번째 인수는 맞춤 간격이고 0은 연속 조작입니다. 이동 중 `SnapToGrid`는 현재 원점을 월드 격자에, `SnapToPoint`와 `SnapToSurface`는 지정한 로컬 기준점을 월드 좌표나 표면 교점에 맞춥니다. 표면을 놓치면 false를 반환합니다. 자기 자신과 자식은 대상에서 제외하세요.

`Commit`은 최대 128건의 기록에 드래그를 한 건으로 추가합니다. `Cancel`은 시작 자세를 복원하고 `Reset`은 현재 자세를 유지하며 기록과 드래그를 지웁니다. `Undo`와 `Redo`는 기록이 없으면 false입니다. 잘못된 입력은 `std::invalid_argument`, 호출 순서 오류와 대상 삭제·부모 변경·외부 로컬 변환 변경은 `std::logic_error`입니다. 외부 변경을 유지하려면 `Reset`하세요.

**측정과 주석.** [Measurement.h](../include/minvex/Measurement.h)의 `Measurement`는 m 기준 월드 좌표를 저장하며 객체 이동을 추적하지 않습니다. `Measure`는 두 점의 거리, 가운데 점을 꼭짓점으로 하는 세 점의 각도(도), 3~256개 꼭짓점의 단순 평면 다각형 넓이를 계산합니다. 첫 점을 끝에 반복하지 마세요. 길이는 `LengthUnit::Meter`, `Centimeter`, `Millimeter`를 사용하고 넓이는 해당 단위의 제곱입니다. 비유한 좌표, 길이가 0인 선분, 연속한 세 점이 일직선인 면 경계, 자기 교차와 비평면 경계는 `std::invalid_argument`입니다.

`SaveMeasurements`와 `LoadMeasurements`는 [MinvexMeasurements v1](../examples/SdkConsumer/Measurements.schema.json) 별도 파일을 사용합니다. 4 MiB, 1,024건, 주석당 UTF-8 1,024바이트 한도입니다. 잘못된 문서는 `InvalidData`, 입출력 오류는 `SceneIo`입니다. `minvex_sdk_selection`에 행동 파일 경로와 출력 측정 파일 경로를 순서대로 전달하면 창 없이 동작을 실행하고 저장한 거리를 다시 읽습니다.

## 절차적 형상

[Geometry.h](../include/minvex/Geometry.h)는 치수, 단면, 경로를 삼각형 메시로 바꿉니다. `MINVEX_BUILD_PLUGINS=ON`으로 빌드한 C++ SDK에서 사용합니다. CPU만으로 생성할 수 있고 플러그인 등록은 필요 없습니다.

```cmake
find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS geometry)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
target_link_libraries(my_app PRIVATE minvex::geometry)
```

```cpp
#include <minvex/Geometry.h>

void AddCoolingParts(lv::Scene& scene) {
    auto fin = lv::MakeGeometryModel(lv::MakeBox({.06f, 1.2f, .8f}));
    auto ids = lv::AddModelArray(scene, fin, {{-1.1f, 0, 0}}, {12, 1, 1}, {.2f, 0, 0});
    auto accent = scene.GetMaterial(ids.front(), 0);
    accent.BaseColor = {.1f, .7f, .6f, 1};
    scene.SetMaterial(ids.front(), 0, accent);

    const lv::Vec3 points[] = {{-1, .7f, 0}, {0, 1, 0}, {1, .7f, 0}};
    auto path = lv::SampleCatmullRom(points);
    scene.AddModel(lv::MakeGeometryModel(lv::MakePipe(path, .08f, .06f)));
}
```

| 함수 | 치수와 경계 |
|---|---|
| `MakeBox`, `MakeSphere`, `MakeCylinder`, `MakeCone`, `MakeCapsule` | 원점 중심입니다. 상자는 XYZ 전체 길이, 구는 반지름, 나머지는 반지름과 Y축 전체 높이를 받습니다. 캡슐 높이는 두 반구를 포함하며 지름 이상입니다. 원주 분할은 3~256, 구와 캡슐의 반구별 분할은 1~128입니다. |
| `MakeRevolution` | `ProfilePoint{반지름, 높이}` 2~256개를 Y축 둘레로 회전합니다. 높이는 엄격히 증가해야 합니다. 반지름 0은 양 끝에서만 허용하며 연속할 수 없습니다. 양 끝을 막습니다. |
| `SampleCatmullRom` | 제어점 사이를 구간당 1~256등분합니다. 열린 경로는 두 끝을 포함하고 닫힌 경로는 첫 점을 반복하지 않습니다. 입력과 출력 각각 최대 4,096점입니다. |
| `MakeExtrusion`, `MakeSweep` | XY 단면은 오목해도 되는 단순 다각형입니다. 3~256점, 구멍·중복·연속한 세 점의 일직선 배치는 허용하지 않습니다. 돌출은 깊이의 절반씩 ±Z로 뻗습니다. 스윕은 접선에 수직인 단면을 경로를 따라 회전시키고 폐곡선에서 남은 비틀림을 분배합니다. |
| `MakeTube`, `MakePipe` | 튜브는 반지름 하나로 속을 채웁니다. 배관은 바깥쪽 반지름과 안쪽 반지름을 순서대로 받으며 `0 < innerRadius < outerRadius`입니다. 열린 경로에서 튜브의 끝은 막고 배관의 끝은 두 벽 사이만 연결합니다. |

단면과 닫힌 경로의 첫 점을 끝에 반복하지 마세요. 경로는 열린 경우 2점, 닫힌 경우 3점 이상이며 최대 4,096점입니다. 길이 0인 구간이나 스윕 방향이 반전되는 경로는 거부합니다. 단면이 너무 커서 구부러진 부분이 접히면 반지름을 줄이거나 경로를 완만하게 바꾸세요. 멀리 떨어진 구간끼리 교차하는지는 검사하지 않습니다.

입력 `std::span`은 호출 중에만 읽습니다. 반환된 `MeshData`는 호출자가 소유합니다. 생성 한도는 메시당 정점 1,000,000개입니다. 생성 함수는 독립된 입력으로 병렬 호출할 수 있습니다. 유한하지 않은 좌표, 잘못된 치수, 퇴화 삼각형과 한도 초과는 `std::invalid_argument`입니다.

**공유와 배치**  `MakeGeometryModel`은 메시와 재질을 가진 단일 파트의 불변 `ModelHandle`을 반환합니다. `AddModelArray`는 첫 변환을 기준으로 부모 로컬 XYZ축에 간격을 더합니다. 축별 개수는 양수이고 곱은 최대 4,096입니다. X가 가장 먼저 증가하는 순서로 `ObjectId`를 반환합니다. 각 객체는 모델을 공유하며 재질과 변환을 따로 바꿀 수 있습니다. 장면 변경은 소유 스레드에서 수행하세요. 생성 매개변수는 장면 파일에 저장되지 않습니다. 다시 만들려면 앱에서 치수와 경로를 보관하세요.

**입체 연산**  `CombineSolids(left, right, operation, rightTransform)`은 오른쪽 메시를 왼쪽 좌표계로 변환해 `SolidOperation::Union`, `Intersection`, `Difference`를 계산합니다. 생략한 변환은 항등이고 차집합은 왼쪽에서 오른쪽을 뺍니다. 빈 결과는 `std::nullopt`입니다. 결과에는 면 법선을 생성하며 입력 재질과 UV를 복사하지 않습니다. [CPU 예제](../examples/SdkConsumer/Geometry.cpp) `minvex_sdk_geometry`는 판에서 원기둥을 빼고 같은 판을 반복 배치합니다.

두 입력 모두 바깥쪽으로 감긴 닫힌 볼록 메시여야 하며 각각 최대 2,048개 삼각형과 정점 8,192개입니다. 오목해진 결과는 다음 연산의 입력으로 사용할 수 없습니다. `SolidVolume`은 동일 위치의 정점을 합쳐 각 모서리에 반대 방향의 두 면이 만나고 각 정점 주위의 면이 한 고리인지 확인한 후 양의 부피를 반환합니다. 최대 정점 1,000,000개, 인덱스 6,000,000개입니다. 좌표가 m이면 결과는 m³입니다.

연산은 입력 크기의 약 100만분의 1을 위치 허용 오차로 사용합니다. 매우 얇은 조각, 거의 겹치는 면, 모서리나 점만 닿는 합집합은 안정적인 결과를 보장하지 않습니다. 열린 경계, 비다양체 연결, 조각 8,192개 초과 또는 경계 결합 후보 비교 예산 6,400만 회 초과는 `std::invalid_argument`입니다. 메시의 자기 교차를 전부 검출하거나 복구하지 않습니다.

**냉각 회로**  [장면](../examples/QuickStart/GeometryScene.h)과 [뷰어](../examples/QuickStart/GeometryViewer.cpp)는 `minvex::geometry`와 `minvex::viewer`를 사용합니다. 추가 예제에서 `minvex_geometry_viewer`를 빌드하세요. 펌프를 `E`로 정지하면 유량이 줄고 배관의 화살표가 어두워지며 멈춥니다. 고온부가 52°C에 이르면 경고가 켜지고 67°C부터 열 입력이 차단됩니다. `E`로 재가동해 51°C 미만으로 식으면 열 입력이 복귀합니다. `L`로 18 kW와 32 kW를 전환하고 `Space`로 일시 정지·재개하거나 `R`로 초기화합니다.

고온부와 저온부의 물이 각각 고르게 섞인다고 가정하고 1/120초 간격으로 열 이동과 방열을 계산합니다. 저온부 온도에 따라 팬 속도가 바뀌고 같은 형상을 공유하는 방열판 12개의 색에는 유량과 양쪽 온도 차가 반영됩니다. 변화 과정을 짧게 보여주기 위해 열용량을 작게 설정한 교육용 모델입니다.

## 데이터 시각화

[실시간 그래프](#실시간-그래프)는 네이티브 C++ 뷰어의 화면 UI에 표시합니다. 아래의 메시 생성 모듈과 별도로 사용할 수 있습니다.

[Visualization.h](../include/minvex/Visualization.h)의 `minvex::visualization`은 `minvex::geometry`를 포함합니다. 시간 제어가 필요하면 `minvex::timeline`도 연결하세요. 두 컴포넌트는 `MINVEX_BUILD_PLUGINS=ON`인 CPU 및 네이티브 C++ SDK에서 사용할 수 있습니다.

```cmake
find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS visualization timeline)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
target_link_libraries(my_app PRIVATE minvex::visualization minvex::timeline)
```

```cpp
#include <minvex/Timeline.h>
#include <minvex/Visualization.h>

void AddSamples(lv::Scene& scene) {
    const lv::ColorScale scale{20, 42};
    const double temperatures[] = {22, 42, 30, 26};
    lv::MaterialAsset flat;
    flat.Unlit = true;
    auto map = lv::MakeHeatmap(temperatures, 2, scale);
    scene.AddModel(lv::MakeGeometryModel(std::move(map), flat));

    lv::Timeline playback;
    playback.AddTrack("temperature", {{0, 22}, {4, 42}, {8, 26}});
    playback.Play();
    const auto frame = playback.Advance(2);
    const auto label = lv::FormatDataLabel(frame.Values.at("temperature"), "C");
    // label == "32.0 C"
}
```

`ColorScale`은 유한한 양의 범위와 0~1의 선형 RGBA 색을 받습니다. `MapColor`는 최솟값·중앙값·최댓값의 색을 구간별로 선형 보간하고 범위 밖에서는 끝 색을 유지합니다. `ColorLegend`는 양 끝을 포함한 2~256개의 균일 간격 눈금을 만듭니다. NaN은 `Missing` 색과 `N/A` 문구에 대응합니다. `FormatDataLabel`은 소수점 아래 0~6자리, 최대 64바이트의 UTF-8 단위를 받아 문자열을 반환합니다. 현재 값을 화면에 표시하려면 `UiCanvas::SetRuntimeText`에 전달하세요.

| 함수 | 좌표와 한도 |
|---|---|
| `MakeHeatmap` | XY 평면의 원점에서 +X 방향으로 한 행을 채운 뒤 +Y로 이동합니다. 열 수로 나누어떨어지는 1~250,000개의 셀과 양의 셀 폭·높이를 받습니다. |
| `MakeBarChart` | +X 방향 간격의 80%가 막대 폭입니다. 높이는 값과 `unitHeight`의 곱이며 음수는 아래로 뻗습니다. 깊이 0은 2D, 양수는 3D입니다. 0과 NaN은 자리를 비웁니다. 각각 최대 250,000개와 41,666개입니다. |
| `MakePointCloud` | `CloudPoint{Position, Value}` 1~65,536개를 정점 6개, 삼각형 8개의 정팔면체로 각각 표시합니다. 반지름은 모델 좌표 단위입니다. |
| `MakeVectorField` | `FieldVector{Origin, Direction}` 1~16,384개를 받습니다. 끝은 시작점에 방향 벡터와 양수 배율의 곱을 더한 위치입니다. 배율 적용 전 크기로 색을 정하며 영벡터는 건너뜁니다. |
| `MakeTrajectory` | 입력 순서대로 2~4,096점의 3D 위치에 튜브를 만듭니다. 누적 거리의 비율에 따라 시작 색에서 끝 색까지 변화합니다. 반지름과 분할 제한은 `MakeTube`와 같습니다. |
| `MakeContours` | Z층 1개인 XY 격자를 각 셀의 최소·최대 좌표를 잇는 대각선으로 나누고 등고선 선분을 반환합니다. 선분은 경로 순서로 연결되어 있지 않습니다. |
| `MakeIsoSurface` | Z층 2개 이상인 격자를 셀당 사면체 6개로 나눕니다. 각 변에서 선형 보간하고 값이 증가하는 쪽으로 면 법선을 정합니다. 격자 외곽은 막지 않습니다. |

`ScalarGrid`의 값은 X, Y, Z 순으로 X가 가장 빨리 증가합니다. 좌표는 `Origin`에서 각 축 인덱스와 해당 `Spacing`의 곱만큼 이동한 위치입니다. 간격은 모두 양수이고 가로·세로는 각각 2 이상입니다. 전체 표본은 최대 262,144개이며 배열 길이가 크기의 곱과 같아야 합니다. 표본과 기준값은 유한해야 합니다. 기준과 같은 값은 높은 쪽에 포함합니다. 평탄한 구간과 경계에서는 닫힌 입체를 보장하지 않습니다.

입력 배열을 가리키는 `std::span`은 빌드 중 유효해야 합니다. 결과는 호출자가 소유하며 독립 입력으로 병렬 생성할 수 있습니다. 그릴 면이 없는 막대·벡터·등치면은 `std::nullopt`, 등고선은 빈 벡터를 반환합니다. 잘못된 차원, 무한대, 퇴화 형상과 메시당 정점 1,000,000개 한도 초과는 `std::invalid_argument`입니다.

### 실시간 그래프

이 소스에서 빌드한 `minvex_quickstart`와 `minvex_standalone`에서 **G**로 [프레임 간격 그래프](../examples/QuickStart/LiveGraph.h)를 켜고 끕니다. 카메라 장면에서는 하단의 **Graph** 버튼도 사용할 수 있습니다. `minvex_standalone --graph`는 그래프를 열고 시작합니다. 세로축은 연속된 `OnSubmitted` 호출 사이의 시간(ms)으로, 프레임 대기 시간이 포함됩니다. 그래프를 켜면 정지한 장면도 계속 그립니다. 닫았다가 열면 새로 측정합니다.

그래프 아래 버튼을 클릭하거나 다음 키를 누르세요. 표시 설정을 바꿔도 쌓인 표본은 유지됩니다. 그래프 위에서는 카메라를 조작할 수 있습니다.

| 키 | 동작 |
|---|---|
| `T` | 영역(Area) → 곡선(Curve) → 채운 곡선(Curve+) → 계단(Step) → 막대(Bars) → 점(Points) → 직선(Line) 순으로 바꿉니다. 곡선 모드에서는 이동평균도 곡선으로 표시합니다. |
| `S` | Curve와 Curve+에서만 사용할 수 있습니다. 곡선 강도를 100% → 75% → 50% → 25% 순으로 바꿉니다. |
| `W` | 10초 → 30초 → 5초 순으로 시간 범위를 바꿉니다. 프레임 간격 그래프에는 5초 다음에 0.5초 확대 보기가 있습니다. |
| `A` | 프레임 간격은 최근 12개, 정류장 온도는 최근 3개 표본의 이동평균을 겹쳐 봅니다. 표본이 적으면 확보한 값만 평균합니다. |
| `P` | 민트(Mint) → 보라(Iris) → 밝은 배경(Paper) 순으로 바꿉니다. |

[Ui.h](../include/minvex/Ui.h)의 `UiCanvas`에 패널을 만들면 센서나 시뮬레이션 값도 표시할 수 있습니다. `minvex::viewer`의 `Viewer::GetUi()` 또는 `minvex::embedded`의 `EmbeddedRenderer::GetUi()`를 사용하세요. 플러그인을 설치할 필요가 없습니다. 그래프 API를 포함한 동일 빌드의 헤더와 라이브러리를 함께 사용하세요.

다음 함수는 모델을 추가한 뷰어에 두 합성 전압을 겹쳐 그립니다. **T**로 주 신호만 채운 곡선과 점 사이에서 전환합니다. 실제 수신값을 쓰려면 `OnFrame`에서 도착한 각 표본의 수신 시각과 측정값을 순서대로 넘기세요.

```cpp
#include <minvex/Viewer.h>
#include <cmath>
#include <stdexcept>

lv::Result<void> ShowWave(lv::Viewer& viewer) {
    auto& ui = viewer.GetUi();
    lv::UiElement panel;
    panel.Kind = lv::UiKind::Panel;
    panel.Layout = {-20, 20, 352, 162, 1, 0, 1, 0};
    panel.Normal.Fill.fill({.025f, .065f, .11f, .95f});
    panel.BlocksInput = false;
    auto added = ui.Add(panel);
    if (!added) return lv::Result<void>::Failure(added.Error());
    const auto id = added.Value();
    lv::UiGraphOptions graph{"Signal", "V", 10};
    graph.Kind = lv::UiGraphKind::CurveArea;
    graph.CurveStrength = .75f;
    graph.LineWidth = 2.5f;
    graph.YRange = lv::UiGraphRange{-2.5, 2.5};
    graph.Reference = lv::UiGraphReference{1.5};
    graph.Decimals = 2;
    graph.Overlays = {{"Target", {1, .75f, .3f, 1}, lv::UiGraphKind::Curve}};
    auto setup = ui.SetRuntimeGraph(id, graph);
    if (!setup) return setup;

    lv::ViewerRunOptions run;
    run.OnInput = [&](lv::Viewer&, const lv::ViewerInputEvent& e) {
        if (e.Type != lv::ViewerInputType::KeyDown || e.Key != lv::ViewerKey::T ||
            e.Repeat || e.Shortcut) return false;
        graph.Kind = graph.Kind == lv::UiGraphKind::CurveArea
            ? lv::UiGraphKind::Points : lv::UiGraphKind::CurveArea;
        auto updated = ui.UpdateGraphOptions(id, graph);
        if (!updated) throw std::runtime_error(updated.Error().Message);
        return true;
    };
    run.OnFrame = [id, t = 0.0](lv::Viewer& v, const lv::ViewerFrameInfo& frame) mutable {
        t += frame.DeltaTimeSeconds;
        const std::array values{2.0 * std::sin(3.0 * t), std::sin(3.0 * t + .4)};
        auto result = v.GetUi().PushGraphSamples(id, t, values);
        if (!result) throw std::runtime_error(result.Error().Message);
    };
    return viewer.Run(run);
}
```

| 항목 | 동작과 한도 |
|---|---|
| `SetRuntimeGraph(id, options)` | 패널 한 개에 주 신호와 추가 신호 최대 3개를 설정합니다. 다시 호출하면 표본을 초기화합니다. `std::nullopt`는 패널을 유지하고 그래프만 제거합니다. |
| `UpdateGraphOptions(id, options)` | 표본을 유지하며 표시 설정을 바꿉니다. 계열은 배열 위치로 구분합니다. 개수 변경은 거부하며 순서를 바꾸면 기존 데이터도 같은 위치의 새 이름과 스타일로 나타납니다. |
| `UiGraphOptions` | `Title`과 `Unit`은 NUL·CR·LF가 없는 UTF-8로 각각 최대 128·32바이트입니다. `Line`은 0~1 범위의 sRGB RGBA입니다. `ShowLabels`의 기본값은 `true`이며 패널이 240×120 논리 픽셀보다 작으면 글자를 생략합니다. 긴 문구는 영역에서 잘립니다. |
| `WindowSeconds` | 양의 유한한 초이며 기본값은 10입니다. 오른쪽 0초는 마지막 표본의 시각입니다. 양 끝을 포함한 시간 구간만 그립니다. 표시 구간 밖의 값도 최근 `MaxUiGraphSamples`(4,096행)까지 보관하므로 범위를 다시 넓힐 수 있습니다. |
| `Overlays` | `UiGraphSeries{Name, Color, Kind, Visible}`의 배열입니다. 이름은 NUL·CR·LF가 없는 UTF-8 1~64바이트입니다. 주 신호와 시간축·세로축·단위를 공유합니다. 숨겨진 계열도 값을 받으며 자동 범위 계산에서는 제외합니다. |
| `PushGraphSample(id, timeSeconds, value, breakBefore = false)` | 주 신호만 있을 때 사용합니다. 시각은 0 이상의 유한한 초, 측정값은 유한한 실수입니다. 같은 시각은 마지막 값과 연결 여부를 교체합니다. 이전 시각은 거부합니다. `breakBefore=true`는 직전 표본과 선을 잇지 않습니다. |
| `PushGraphSamples(id, timeSeconds, values, breakBefore = false)` | 같은 시각 규칙을 따릅니다. 한 시점의 주 신호와 추가 신호를 순서대로 `std::span<const double>`에 담습니다. 숨긴 계열까지 포함해 개수가 맞고 모두 유한해야 한 행을 갱신합니다. 연결 여부는 모든 계열에 적용됩니다. |

**표현 설정**은 `UiGraphOptions`에서 지정합니다. 패널 위치·크기·배경색·글자색은 [화면 UI](#화면-ui)의 `UiLayout`과 `UiStyle`로 설정합니다.

| 설정 | 동작과 범위 |
|---|---|
| `Kind` | `UiGraphKind::Line`은 직선, `Curve`는 측정점을 지나는 곡선입니다. `Area`(기본값)와 `CurveArea`는 각각 직선과 곡선 아래를 그라데이션으로 채웁니다. `Step`은 다음 시각까지 직전 값 유지, `Bars`는 기준값에서 뻗는 막대, `Points`는 개별 관측점입니다. |
| `CurveStrength` | 패널의 모든 `Curve`와 `CurveArea`에 적용합니다. 0은 직선, 1(기본값)은 구간별 단조 3차 보간이며 사이 값은 두 모양을 섞습니다. 0~1의 유한한 값만 받습니다. |
| `LineWidth`, `MarkerRadius`, `FillOpacity` | 선 굵기 0.5~12, 점 반경 0~10 논리 픽셀, 영역 채움 강도 0~1입니다. 반경 0은 일반 표본의 점을 생략하며 `Points`에서는 반경 3을 사용합니다. `ShowLatest`로 마지막 점 강조를 켜고 끕니다. |
| `BarWidth`, `BarBaseline` | 막대의 최대 폭은 1~128 논리 픽셀입니다. 기준값은 유한한 수이며 기본값은 0입니다. 같은 시각의 여러 막대는 나란히 표시하고 촘촘한 표본은 묶음 안의 양쪽 극값을 보존합니다. |
| `YRange` | 기본은 표시 중인 값과 기준선, 막대 기준값에 맞춘 자동 범위입니다. 일정한 값은 중앙에 표시합니다. `UiGraphRange{최솟값, 최댓값}`으로 고정하면 범위를 벗어난 점은 경계에 표시하고 최신 수치는 실제 값을 사용합니다. 두 값은 유한하고 최솟값이 더 작아야 합니다. |
| `Reference`, `ShowGrid`, `GridColor` | `UiGraphReference{값, 색상}`은 범위 안의 유한한 기준값을 수평 점선으로 그립니다. 격자는 기본으로 표시하며 색상을 생략하면 패널 글자색을 흐리게 사용합니다. |
| `Decimals` | 소수점 아래 0~6자리입니다. 생략하거나 고정 소수점 결과가 12자를 넘으면 유효숫자 5자리로 표시합니다. |

곡선은 표본 사이의 시간 간격을 반영하며 이웃한 두 표시값의 범위를 벗어나지 않습니다. 한 점은 점으로, 연결된 두 점만 있으면 직선으로 표시합니다. `breakBefore`로 끊은 구간과 표시 시간 범위 밖의 표본은 곡선 기울기에 영향을 주지 않습니다. 새 표본이 들어오면 직전 구간의 곡선 모양이 달라질 수 있습니다. 원래 값은 유지됩니다.

설정과 표본은 캔버스가 복사합니다. 생성 스레드에서 호출하고 다른 스레드의 수신값은 큐로 전달하세요. 그래프는 저장·실행 취소·문서 수정 상태에서 제외됩니다. 같은 패널을 숨겨도 입력을 받습니다. 패널을 삭제하거나 종류를 변경하면 표본을 버립니다. UI 파일을 다시 열 때는 새 ID에 그래프를 설정하세요.

네 함수는 `Result<void>`를 반환합니다. 다른 스레드에서 호출하면 `WrongThread`, 없는 ID는 `InvalidHandle`, 패널이 아닌 요소에 설정하거나 잘못된 옵션·표본을 전달하면 `InvalidArgument`입니다. 그래프를 설정하지 않은 요소에 표본을 보내거나 설정을 갱신하면 `InvalidState`입니다. 잘못된 입력은 기존 표본과 설정을 유지합니다.

## 시간 제어

[Timeline.h](../include/minvex/Timeline.h)의 `Timeline`은 키와 입력 기록을 소유하며 0초에서 멈춘 상태로 시작합니다. `AddTrack`은 채널마다 시간이 엄격히 증가하는 `TimelineKey{Time, Value}` 배열을 받습니다. 시간은 0 이상의 유한한 초, 값은 유한한 실수입니다. 채널 이름은 중복 없이 UTF-8 1~128바이트이며 `time`은 예약어입니다. 최대 64채널, 채널당 65,536키, 전체 524,288키입니다.

- `AddTrack` 기본값은 선형 보간 `Linear`입니다. `DataRecording` 생성자는 기록의 각 열을 트랙으로 만들고 기본값으로 직전 표본 유지 `Step`을 씁니다. `SetInterpolation`으로 채널마다 변경합니다. `SmoothStep`은 정규화한 구간 위치 u에 u²(3−2u)를 적용합니다.
- `Duration()`은 가장 늦은 키 시각이며 트랙별 구간 밖에서는 첫 값 또는 마지막 값을 유지합니다. `Sample()`은 현재 프레임을 반환합니다. `Seek(seconds)`는 0초와 끝 사이로 제한해 이동하고 재생 여부는 유지합니다.
- `Play()`와 `Pause()`로 재생을 전환합니다. `SetRate`는 0이 아닌 유한한 배율을 받으며 음수면 역재생합니다. `Advance(elapsedSeconds)`에 0 이상의 경과 시간을 전달합니다. 재생 방향의 끝에 도달하면 멈춥니다.
- `Record`는 현재 시각에 입력을 추가합니다. 같은 시각에는 등록 순서를 유지합니다. `Inputs()`는 다음 기록 변경 전까지 빌려 쓰는 뷰입니다. `SetInputs`는 정렬되고 재생 범위 안에 있는 입력으로 교체합니다.
- `TimelineFrame::Latest`는 해당 시각까지 이벤트 이름별 마지막 입력입니다. 0초 입력과 탐색 후 복원에 사용하세요. `Events`에는 전진 재생에서 이전 시각을 제외하고 새 시각까지 지난 입력만 들어갑니다. 정지·탐색·역재생 중에는 비어 있습니다. 되감은 뒤 다시 전진해 같은 입력을 지나면 다시 한 번 전달됩니다.

`ApplyTimelineFrame`은 장면 소유 스레드에서 `TimelineBindings`의 객체 속성과 카메라 위치·목표를 적용한 뒤 `SampleSimulation`에 절대 시각을, `UpdateUi`에 같은 프레임을 전달합니다. 비워 둔 카메라 축은 유지합니다. 역탐색 가능한 시뮬레이션 상태 복원은 앱에서 구현합니다. 콜백은 호출 중에만 프레임을 참조할 수 있습니다. 각 타임라인은 한 스레드에서 관리하고 같은 상태를 동시에 변경하지 마세요. 잘못된 키·입력은 `std::invalid_argument`, 장면 적용 실패는 `Result<void>`입니다. 콜백 예외는 `CallbackFailure`이며 앞선 변경은 유지됩니다.

`SaveTimelineInputs`와 `LoadTimelineInputs`는 [MinvexTimelineInputs v1](../examples/SdkConsumer/TimelineInputs.schema.json) JSON을 사용합니다. 파일당 4 MiB, 최대 4,096건, 이벤트 이름과 객체 키는 각각 최대 UTF-8 128바이트입니다. 입력에는 시각·이벤트 이름·객체 키·수치만 포함됩니다. 트랙과 장면은 앱이 별도로 제공합니다. 문서 오류는 `InvalidData`, 입출력 오류는 `SceneIo`입니다. [CPU 예제](../examples/SdkConsumer/Timeline.cpp) `minvex_sdk_timeline`에 [rack.csv](../examples/SdkConsumer/rack.csv)와 입력 기록을 저장할 JSON 경로를 순서대로 지정하세요.

### 데이터센터

[데이터센터 뷰어](../examples/QuickStart/DataCenter.cpp)는 [예시 기록](../examples/QuickStart/DataCenterScene.h)으로 랙 A~F의 전력과 배기 온도를 8초 동안 재생합니다. 전면 막대의 높이는 전력에 비례합니다. 막대·상단 띠·배기 점군의 색과 점군 높이는 해당 랙의 온도를 따릅니다. 점군은 각 팬의 배기구에 붙어 회전하며, 팬 각도는 재생 시점까지의 누적 전력량을 반영합니다. 합성 데이터를 시각화한 예제라서 실제 공기 흐름이나 장비 온도를 예측할 수 없습니다.

처음에 D 랙을 클릭한 뒤 `Space`를 눌러 보세요. 흰색 선택 표시와 상세 수치는 D에 유지되고, 가장 뜨거운 배기구의 조명은 시작 시 E(25°C)에서 4초에 B(42°C, 4.8 kW)로 옮겨 갑니다. 최고 온도가 36°C 이상이면 해당 랙에 빨간 테두리가 켜집니다. 8초에는 B가 26°C로 식어 경고가 사라집니다. 왼쪽 방향키로 4초까지 되돌리면 같은 위치와 온도에서 경고를 다시 볼 수 있습니다.

랙을 클릭해 선택하고 `Space`로 재생·정지합니다. 좌우 방향키는 1초씩 탐색하고, 위아래 방향키는 0.25~4배 범위에서 배속을 두 배 또는 절반으로 바꿉니다. `Home`·`End`는 양 끝으로 이동합니다. 탐색하면 재생이 일시 정지됩니다. `R`은 선택 기록을 지우고 기본 선택 B, 1배속, 0초로 되돌립니다.

`minvex_datacenter --record picks.json`은 종료할 때 랙 선택을 새 파일에 저장합니다. `--replay picks.json`은 선택을 불러와 재생합니다. 재생 조작 자체는 기록하지 않습니다. 배기 점군의 밀도에 따른 비용은 [일반·고밀도 측정](#플러그인-장면의-성능-측정)으로 비교합니다.

## 건축과 지도

`MINVEX_BUILD_PLUGINS=ON`인 CPU 및 네이티브 SDK에서 세 컴포넌트를 각각 선택할 수 있습니다. 다음 예제는 기존 C++20 타깃 `my_app`에 연결합니다.

```cmake
find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS architecture gis exchange)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
target_link_libraries(my_app PRIVATE minvex::architecture minvex::gis minvex::exchange)
```

```cpp
#include <minvex/Architecture.h>
#include <minvex/Gis.h>

void AddSite(lv::Scene& scene) {
    lv::MapFrame frame({126.978, 37.5665, 0});
    auto p = frame.Local({126.9781, 37.5665, 0});
    float width = static_cast<float>(p.X);
    lv::FloorPlan plan;
    plan.Boundary = {{0,0}, {width,0}, {width,5}, {0,5}};
    plan.Walls = {{{0,0}, {width,0}, .2f, {
        {lv::OpeningKind::Door, .5f, 1, 0, 2.1f},
        {lv::OpeningKind::Window, 2, 1.5f, .9f, 1.3f}
    }}};
    auto floor = lv::AddFloorPlan(scene, plan);
    scene.SetVisible(floor.Doors.front(), false);
}
```

[Architecture.h](../include/minvex/Architecture.h)의 `AddFloorPlan`은 위 예제에서 슬래브와 벽 하나를 만듭니다. 문을 숨기면 벽의 개구부가 보입니다. `FloorInstance`에는 층의 `Root`, 바닥 `Slab`, 벽 그룹과 문·창 개별 객체의 ID가 있습니다. `PlanMaterials`로 각 재질을 지정할 수 있습니다. 단위는 m입니다.

- `Boundary`는 XZ 평면의 단순 다각형입니다. 꼭짓점 3~256개를 주고 마지막에 첫 점을 반복하지 마세요. 구멍, 중복점, 일직선상에 이어지는 세 점은 지원하지 않습니다. 바닥 윗면은 `Elevation` 높이이고 두께만큼 아래로 뻗습니다.
- `Walls`에는 경계와 별개로 중심선과 두께를 지정합니다. 최대 256개이며 모서리 겹침을 자동으로 잘라내지 않습니다. 벽마다 직사각형 개구부 최대 64개, 층마다 벽 조각과 문·창 합계 최대 4,096개입니다.
- `WallOpening`은 종류, 시작점에서 가까운 변까지의 거리, 폭, 바닥에서 하단까지의 높이, 개구부 높이 순입니다. 문 하단은 0입니다. 개구부는 벽 안에 있어야 하며 서로 겹칠 수 없습니다.

### GeoJSON과 지도 타일

[Gis.h](../include/minvex/Gis.h)의 `GeoPoint`는 WGS84 경도·위도(도)와 고도(m) 순입니다. `ProjectMercator`와 `UnprojectMercator`는 Web Mercator 동·북 좌표(m)로 왕복합니다. 투영과 타일은 위도 ±85.0511287798066° 이내에서 사용하세요. `MapFrame::Local`은 원점을 기준으로 동쪽 +X, 위 +Y, 남쪽 +Z인 `double` 좌표를 반환합니다. `Geographic`으로 역변환하고 `Rebase`로 원점을 옮깁니다. 날짜변경선을 넘을 때 가까운 경도 차이를 택하고 원점 위도의 수평 축척을 고정하므로 넓은 지역의 측량에는 적합하지 않습니다.

`LoadGeoJson`은 [GeoJSON](https://www.rfc-editor.org/rfc/rfc7946.html)의 Point, LineString, Polygon과 각각의 Multi 형식, GeometryCollection, Feature, FeatureCollection을 읽습니다. 다중 형상은 개별 `GeoFeature`로 풀고 `properties.name`만 보존합니다. null 형상은 건너뜁니다. `Paths`의 다각형은 외곽선, 내부 고리 순이며 닫는 점을 포함합니다. [CPU 예제](../examples/SdkConsumer/Spatial.cpp)처럼 내부 고리가 없는 외곽선에서 닫는 점을 빼고 평면도를 만드세요. 입력은 최대 16 MiB, 좌표 262,144개, 결과 16,384개, 중첩 깊이 16, 이름은 UTF-8 1,024바이트입니다. 경도 ±180°, 위도 ±90°이며 사용자 정의 `crs`는 받지 않습니다.

`TileAt`과 `GetTileBounds`는 [XYZ 타일](https://wiki.openstreetmap.org/wiki/Slippy_map_tilenames)의 줌 0~22에서 타일과 북서·남동 모서리를 구합니다. `MakeMapTile`에는 첫 행이 북쪽인 정사각 RGBA8 `ImageAsset`(한 변 1~4,096픽셀), 비어 있지 않은 출처(UTF-8 최대 1,024바이트), 로컬 Y 높이를 전달합니다. 앱에서 이미지를 준비하고 `MapTile::Model`과 함께 `Attribution`을 화면에 표시하세요. 네트워크 다운로드와 캐시는 제공하지 않습니다.

`minvex_sdk_spatial site.geojson`은 [예시 입력](../examples/SdkConsumer/site.geojson)의 첫 외곽선으로 층을 만듭니다. 네이티브 예제 [`minvex_site`](../examples/QuickStart/Site.cpp)는 실행 파일 옆의 같은 입력과 자체 생성한 지도를 사용합니다. [2층 건물](../examples/QuickStart/SiteScene.h)에서 지붕 패널 14장(합계 5.6 kWp), 배터리(8 kWh, 충·방전 한도 3 kW), 건물 부하와 전기차 충전기의 전력 수지를 1분 단위로 계산합니다. 일사량에 맞춰 차양과 조명이 바뀌며 남는 전력은 배터리에 저장하거나 전력망으로 보냅니다.

08시에 저장량 2 kWh로 시작하고 실제 1초마다 30분씩 진행합니다. `Space`로 멈추고 `N`으로 6시간씩 진행해 오후의 발전과 야간 소비를 비교하세요. `C`로 흐린 날씨를 적용하고 `E`로 3.6 kW 전기차 충전을 켜면 발전량과 전력망에서 받는 전력의 변화를 확인할 수 있습니다. `B`로 배터리 사용을 끄거나 켜고 `R`로 초기화합니다. 날씨와 재실 시간은 예시로 정한 값이며 배터리 손실은 생략합니다. `--model`로 불러온 별도 모델에는 이 에너지 계산을 적용하지 않습니다.

### IFC와 CAD 변환

IFC만 사용하면 `ifcopenshell==0.8.5`, STEP·IGES만 사용하면 `cadquery-ocp-novtk==7.9.3.1.1`을 설치할 수 있습니다. 아래 의존성 파일은 두 패키지를 모두 지정합니다.

원본은 선택형 Python 도구로 한 번 변환합니다. 소스 루트 또는 설치본의 `share/minvex`에서 가상환경을 활성화한 뒤 실행하세요. 마지막 두 명령은 빌드한 예제 실행 파일이 검색 경로에 있을 때 사용할 수 있습니다.

```sh
python -m pip install -r tools/MinvexExchange-requirements.txt
python tools/MinvexExchange.py input.step part.json --deflection-mm 0.05
minvex_sdk_exchange part.json
minvex_site --model part.json
```

- IFC(`.ifc`)는 IfcOpenShell로 형상이 있는 건축 요소와 건물·층 계층을 읽습니다. 벽에서 빠진 개구부는 경계 정보만 둡니다. 전체 BIM 속성이나 편집 이력은 보존하지 않습니다.
- STEP(`.step`, `.stp`)과 IGES(`.iges`, `.igs`)는 OCP로 면이 있는 부품과 조립 구조를 읽습니다. STEP은 단일 길이 단위(mm, cm, m, 인치, 피트), IGES는 헤더의 단위를 사용합니다. `--deflection-mm`는 삼각형 근사에 요청하는 값으로 기본 0.1, 범위는 0 초과 1,000 이하입니다. 모든 곡면의 최대 오차를 보장하지 않습니다.

[Exchange.h](../include/minvex/Exchange.h)의 `LoadExchange`는 Python 없이 [MinvexExchange v1 JSON](../examples/SdkConsumer/Exchange.schema.json)을 읽습니다. 원본의 Z축을 위로 보고 (X, Z, −Y)로 변환하며 배치를 정점에 반영합니다. `EngineeringModel::Unit`과 `MetersPerUnit`은 원본 단위와 배율입니다. `BoundsMeters`가 있는 노드에서 `BoundsMeters->Size()`로 축별 크기를 얻습니다. IFC 경계는 메시에서 구하고 CAD 경계와 `CylinderRadiiMeters`는 원본 형상에서 구합니다. 모두 m 단위의 `double`입니다. 화면 좌표는 첫 표시 부품의 최소 경계점 또는 직접 전달한 `originMeters`를 뺀 뒤 `float`로 바꿉니다.

원본은 최대 256 MiB, JSON은 최대 64 MiB, 노드 4,096개, 깊이 128, 전체 삼각형 인덱스 999,999개, 부품당 정점 1,000,000개와 원통 반지름 65,536개까지입니다. 부모는 자식보다 앞에 있어야 합니다. [CPU 예제](../examples/SdkConsumer/Exchange.cpp)처럼 `AddExchange`를 호출하면 `EngineeringInstance::Objects`가 문서 순서로 채워집니다. 그룹과 개구부에는 그릴 모델이 없습니다.

`LoadGeoJson`과 `LoadExchange`는 값을 소유하는 `Result`를 반환합니다. 형식 오류는 `InvalidData`, 입출력 오류는 `SceneIo`입니다. 평면도와 지도 계산의 잘못된 인수는 `std::invalid_argument`를 일으킵니다. 두 장면 추가 함수는 `Scene` 소유 스레드에서 호출하세요. 선택한 부모 아래에 하위 트리를 만들고 실패하면 새 트리를 제거합니다. 장면이 모델 참조를 보유하며, 반환된 `Root`를 제거하면 그 아래의 ID도 무효가 됩니다.

## 교차로와 온도장

`minvex_lab`은 `MINVEX_BUILD_PLUGINS=ON`, `MINVEX_BUILD_SIMULATION=ON`인 네이티브 SDK 예제입니다. [도시 교통 장면](../examples/QuickStart/LabScene.h)은 가로·세로 도로 각 3개가 만나는 교차로 9곳을 보여줍니다. [도로와 신호기](../examples/QuickStart/TransitStreet.h)에는 정류장 4곳, 정지선, 횡단보도와 진입 방향별 차량 신호기 36개가 있습니다. 차량 신호는 위에서부터 빨강·노랑·초록입니다. 중앙 교차로의 동쪽과 남쪽 횡단보도는 손바닥으로 정지, 걷는 사람으로 통행을 표시합니다.

기본 시점은 두 버스가 갈라지면 구역을 넓게 보여 주고, 중앙 교차로로 돌아오면 하차 지점을 가까이 보여 줍니다. `C`를 누를 때마다 환승 지점, 정류장 옆, 구역 전체 순으로 시점이 바뀝니다. 마우스로 시점을 조절하면 자동 이동이 멈춥니다. `C`로 환승 지점에 돌아오거나 기본 시점에서 `R`로 초기화하면 다시 자동으로 움직입니다.

`N`은 다음 주요 시각에서 일시 정지합니다. 2.5초에 승차하고 5.5초에 주황색 버스가 첫 우회전을 합니다. 20초에는 공원 모퉁이, 24.3초에는 시계탑 블록 모퉁이, 40.5초와 44.8초에는 각각의 하차 장면을 볼 수 있습니다. 51초에 한 번 더 누르면 처음으로 돌아갑니다. `Space`는 재생·일시 정지, `R`은 처음으로 이동 후 일시 정지, `A`는 주황색 버스의 합성음 켜기·끄기입니다.

[대중교통 예제](../examples/SdkConsumer/Transit.h)는 0.1초 간격으로 교통과 보행을 계산합니다. 주황색 버스는 서쪽에서 출발해 공원을 반시계 방향으로 돌아 남쪽 정류장까지 약 142 m를 달립니다. 파란색 버스는 북쪽에서 출발해 시계탑 블록을 시계 방향으로 돌아 동쪽 정류장까지 약 128 m를 달립니다. 두 노선 모두 다섯 번 회전하며 승객 두 명씩을 태웁니다. 보라색과 청록색 무리는 각각 남쪽과 동쪽 횡단보도를 이용합니다. 주변 도로에서는 차량 16대가 두 차례 운행하고 인도에서는 24명이 걷습니다. 화면의 승차·도착 수는 중앙의 8명만 집계합니다. 뷰어는 차량과 사람의 위치와 버스의 방향을 프레임 사이에 보간하고 신호·승하차·도착은 계산 시점에 반영합니다. 노선·배차·신호 주기는 이 가상 구역에 맞춰 고정했습니다.

`V`로 장면을 바꾸면 새 장면이 초기 상태로 시작합니다. `minvex_lab --thermal`은 온도장부터 엽니다. 왼쪽은 325 K 이상인 복셀, 오른쪽은 300~400 K 범례를 붙인 Z축 투영입니다. `E`를 누르면 앞쪽 복셀을 걷어내고 오른쪽에 중앙 단면을 표시합니다.

C++20 타깃 `my_app`에서 필요한 컴포넌트만 선택할 수 있습니다. `crowd`는 Simulation이 필요합니다. 나머지 네 컴포넌트는 Simulation 없이도 사용할 수 있습니다.

```cmake
find_package(Minvex 2.2.3 CONFIG REQUIRED COMPONENTS traffic crowd volume field audio)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
target_link_libraries(my_app PRIVATE minvex::traffic minvex::crowd minvex::volume minvex::field minvex::audio)
```

```cpp
#include <minvex/Field.h>
#include <minvex/Traffic.h>
#include <stdexcept>

void RunLab() {
    lv::Traffic road({{0,0,0}, {20,0,0}}, {{0,1,5,{80,0,50}}}, {{{0}}});
    for (int i=0; i<40; ++i) road.Step();
    if (road.Vehicles()[0].ArrivalTick != 40) throw std::runtime_error("arrival");

    lv::FieldFrame heat;
    heat.Width = 3;
    heat.Values = {300,400,300};
    auto step = lv::Diffuse(heat, .1, 1);
    auto plane = lv::SliceVolume(step.Grid(), lv::VolumeAxis::Z, 0, {300,400});
    if (step.Values[1] != 380 || plane.Image.Width != 3) throw std::runtime_error("heat");
}
```

[CPU 예제](../examples/SdkConsumer/Lab.cpp)는 `minvex_sdk_lab field.json`으로 실행합니다. [입력 파일](../examples/SdkConsumer/field.json)의 온도를 한 번 갱신하고 [도로망과 보행로](../examples/SdkConsumer/LabData.h), 합성음의 주파수도 출력합니다. 이 모듈들은 장면과 시간을 직접 소유하지 않습니다. 시뮬레이션과 음성 인스턴스는 호출 스레드 하나에서 다루고 `span`으로 받은 결과는 다음 변경 전에 복사하세요. 잘못된 계산 입력에는 `std::invalid_argument`가 발생합니다.

### 차선과 보행자

[Traffic.h](../include/minvex/Traffic.h)의 `Traffic`은 노드 좌표(m), 단방향 직선 차선, 차량별 연결 차선 목록과 출발 거리(m)를 소유합니다. `Step`은 차선별 선두부터 제한 속도(m/s)와 최소 중심 간격을 적용한 뒤, 같은 교차로의 동시 진입을 시드로 정해진 순서로 처리합니다.

- `LaneSignal`의 주기·시작·녹색 길이는 틱 수입니다. 이동 전 틱을 주기로 나눈 나머지가 시작 이상, 시작과 길이의 합 미만일 때 통과합니다. 녹색 구간은 한 주기 안에 둡니다. `Junction`은 0이면 종점 노드를 기준으로, 1~256이면 같은 번호의 정지선을 한 묶음으로 잠급니다. 잠금 간격은 `ClearanceTicks`입니다.
- `TickSeconds`는 0 초과 1 이하입니다. 차선 길이는 `Separation` 이상, 한 틱의 주행 거리는 이 간격 이하여야 합니다. 노드 2~4,096개, 차선 1~8,192개, 차량 최대 1,024대, 경로당 차선 1~128개입니다.
- `Crossings`는 최종 도착을 포함한 통과 기록입니다. 차량·노드 인덱스는 0부터, 완료 틱은 1부터 시작합니다. `Vehicles`의 `ArrivalTick`이 0이면 운행 중입니다. 남는 이동 거리는 다음 차선에 넘기지 않습니다. `Reset`은 출발 배치로 돌아갑니다. 차량 동역학, 자동 차선 변경, 일반 교차 형상 충돌은 모델링하지 않습니다.

[Crowd.h](../include/minvex/Crowd.h)의 `Crowd`는 `NavigationGrid`와 보행자 1~128명의 출발점·목적지·속도를 받아 [Simulation](../include/minvex/Simulation.h)으로 이동합니다. 이동 구간이 다른 사람의 예약 위치에 반지름 두 배보다 가까워지면 그 틱에는 제자리에 머뭅니다. 입력 순서로 위치를 예약하므로 교착이 생길 수 있습니다. `SetObstacle`과 `RemoveObstacle`은 통로를 변경합니다. `Reset`은 현재 장애물을 유지하고 사람을 초기화합니다. `People`은 도착자를 포함하고, `Density`는 X가 먼저 변하는 XZ 셀별 인원/m²입니다. `Stats`의 `Queued`는 이동 거절·차단·정체·경로 없음 상태의 합계입니다.

### 복셀과 물리량

[Volume.h](../include/minvex/Volume.h)의 `ScalarGrid`는 X가 가장 빠르고 다음이 Y, Z인 유한한 실수 배열을 빌립니다. 원점은 첫 복셀의 중심이고 세 축 간격은 양수입니다. 한 축 1~512개, 총 4,194,304개(단정밀도 표본 16 MiB)까지입니다. `MakeVoxelSurface`는 임계값 이상인 복셀의 노출 면만 만듭니다. 해당 복셀이 없으면 빈 `optional`을 반환하고 정점 1,000,000개를 넘으면 실패합니다.

| 함수 | 반환 결과 |
|---|---|
| `SliceVolume` | 0부터 시작하는 축별 단면. X·Y·Z축 단면의 화면 오른쪽과 위쪽은 각각 (+Z,+Y), (+X,+Z), (+X,+Y)입니다. |
| `RenderVolume` | 축의 최솟값부터 앞뒤 순서로 누적한 CPU 직교 투영. 각 복셀의 불투명도는 `1-exp(-소광계수 × 축 간격 × 정규화한 값 × 색상 알파)`입니다. 소광계수는 양수이며 간격이 m라면 단위는 1/m입니다. |

두 결과의 `VolumeImage`는 RGBA8 이미지와 첫 픽셀 중심 `TopLeft`, 한 픽셀 이동 벡터 `Right`, `Down`을 소유합니다. 색상은 `ColorScale`을 사용하며 투영 결과는 알파를 미리 곱하지 않습니다.

[Field.h](../include/minvex/Field.h)의 `LoadField`는 [MinvexField v1 JSON](../examples/SdkConsumer/Field.schema.json) 한 시점(최대 32 MiB)을 읽어 `Result<FieldFrame>`으로 반환합니다. 형식·단위 오류는 `InvalidData`, 입출력 오류는 `SceneIo`입니다. 시간은 초, 위치와 간격은 m입니다. 온도는 `temperature`와 `K`, 농도는 `concentration`과 `kg/m3`로 음수가 아닌 값을 씁니다. 속도는 `velocity`와 `m/s`로 XYZ 세 성분을 씁니다. 스칼라 `Grid()`는 원본 프레임이 소유하는 배열을 참조합니다. 속도는 `FlowVectors`로 축마다 1~512칸 간격으로 추출해 최대 16,384개까지 `MakeVectorField`에 넘깁니다.

`Diffuse`는 교육용 열전도·농도 확산을 일정한 양의 확산계수 D(m²/s)로 한 단계 계산해 새 프레임을 반환합니다. 표본이 하나인 축은 계산에서 빼고, 나머지 축의 양쪽 끝은 고정합니다. 명시적 유한차분의 안정 조건 `0 < D × Δt × Σ(1/간격²) ≤ 0.5`를 벗어나면 거부합니다. 유동장은 외부에서 계산한 결과만 읽습니다. 이류·복사·연성 유동 해석은 포함하지 않습니다.

### 스마트 정류장과 온도 입력

[스마트 정류장](../examples/QuickStart/SmartStop.cpp)은 네이티브 SDK의 `minvex_smart_stop` 타깃입니다. 장치 없이 실행하면 [온도 기록](../examples/SdkConsumer/temperature.csv)을 읽습니다. 30°C 이상이면 전광판 위에 빨간색 `! HIGH` 표지와 왼쪽 경고등이 켜집니다. 정상일 때는 둘 다 꺼집니다. 3초 동안 새 표본이 없으면 숫자가 황색 가로선으로 바뀝니다. 화면 위쪽에 입력 종류, 마지막 온도, 표본 나이, 수신 시각과 세션 번호가 표시됩니다. 시각은 첫 수신을 0으로 한 초 단위입니다. 전광판 숫자의 범위는 반올림 후 −9.9~99.9°C입니다. 범위를 벗어난 수치는 위쪽 정보창에서 확인하세요.

| 동작 | 사용 방법 |
|---|---|
| 외형 전환 | `1`은 경량 A, `2`는 도로·보도 재질 B, `3`은 모델을 교체한 C, `4`는 조명과 하늘 노출을 조정한 D입니다. 시작할 때 `--look D`처럼 지정할 수 있습니다. |
| [온도 그래프](#실시간-그래프) | 오른쪽 위에 온도와 30°C 기준선을 표시합니다. 막대도 30°C에서 시작합니다. `G`로 숨긴 동안에도 표본은 쌓입니다. 세션이 바뀌거나 표본 간격이 3초 이상이면 선을 끊고 이동평균 계산을 다시 시작합니다. 입력을 다시 열면 표본만 초기화합니다. `--benchmark`에서는 그래프를 끕니다. |
| 패키지 선택 | 실행 파일 옆 `stop/surfaces.glb`를 쓰거나 `--pack 경로`로 지정합니다. [생성 도구](../examples/QuickStart/stop/make-surfaces.mjs)로 만든 미터 단위, +Y 위쪽, 교차로 중심 원점의 전용 묶음입니다. 검사를 통과하지 못하면 원인을 출력하고 A로 돌아갑니다. |
| 재생과 실시간 전환 | `--replay 기록.csv`와 `--live 수신.csv`를 함께 주면 마지막에 지정한 쪽으로 시작합니다. `R`은 지정한 기록 또는 동봉 기록을 처음부터 재생하고 `L`은 지정한 실시간 파일을 따라갑니다. `Esc`로 종료합니다. |
| 품질과 성능 | 기본은 Low 1280×720입니다. `--high`로 High를 요청합니다. `--benchmark 결과.json`은 고정 시계로 기록을 재생해 텔레메트리를 저장하고 장면 구성 시간, 첫 제출 시간, 프로세스 최대 상주 메모리를 출력합니다. |

**Raspberry Pi 수집 예제**에서 [PiTemperature.py](../examples/SdkConsumer/PiTemperature.py)는 Linux 드라이버가 제공하는 정수 밀리섭씨 파일 하나를 읽습니다. 보드의 센서 종류와 드라이버에 맞는 파일을 지정하세요. 아래 예시 주소는 보드의 LAN 주소로 교체합니다. 기본 바인딩은 `127.0.0.1`입니다. 수집 예제는 인증이나 암호화를 제공하지 않으므로 신뢰하는 시험망에서만 사용하세요.

```sh
python3 PiTemperature.py --device stop-1 --sensor /sys/class/hwmon/hwmon0/temp1_input --bind 192.168.1.42
```

PC의 [TemperatureBridge.mjs](../examples/SdkConsumer/TemperatureBridge.mjs)는 Node.js 24에서 실행합니다. 뷰어를 먼저 열고 다음 줄을 별도 터미널에서 실행합니다. 아래 예시는 뷰어가 실행 경로에 있고 두 터미널의 작업 폴더가 `examples/SdkConsumer`인 경우입니다. 새 파일명을 사용하세요.

```sh
minvex_smart_stop --live run.csv --audit submitted.csv
node TemperatureBridge.mjs http://192.168.1.42:8080/temperature stop-1 run.csv --duration 1800
```

브리지는 1초마다 `GET /temperature`를 요청합니다. 응답은 초 단위 `time`과 섭씨 `tempC`를 담은 JSON 객체입니다. `X-Minvex-Device`, `X-Minvex-Session`, `X-Minvex-Sequence` 헤더로 장치·수집기 시작 세션·순번을 확인합니다. 수집기가 재시작되면 새 세션이 시작됩니다. 중복, 역순, 이전 세션과 다른 장치의 입력은 유효 시간을 갱신하지 않습니다. 이 예제는 단일 장치의 읽기 전용 입력을 다룹니다.

[TemperatureFeed.h](../examples/QuickStart/TemperatureFeed.h)는 PC 수신 경과 초, 세션 세대, 순번, 섭씨, PC 수신 Unix 밀리초 순서의 `time,session,sequence,tempC,receivedUnixMs` CSV를 읽습니다. UTF-8 줄바꿈으로 끝난 행만 사용합니다. 파일은 4 MiB, 표본 65,536개, 세션 4,096개, 온도 −273.15~1,000°C까지입니다. 장치 시각과 수신 실패 원인은 `run.csv.ndjson`에 남습니다. 송신기와 뷰어가 종료된 뒤 아래 명령으로 제출 기록을 대조하거나 장치 없이 재생합니다.

```sh
node AuditTemperature.mjs run.csv submitted.csv
minvex_smart_stop --replay run.csv --look D
```

`--audit`에서는 출처를 고정합니다. [AuditTemperature.mjs](../examples/SdkConsumer/AuditTemperature.mjs)는 수신 표본과 각 표본이 처음 반영된 프레임을 대조합니다. 정상 구간 지연은 최초 표본, 세션 변경 직후와 3초 이상 공백 직후를 제외한 PC 수신부터 제출까지입니다. 두 시각 모두 PC의 시스템 시각을 사용하므로 측정 중 시계 조정은 결과에 영향을 줍니다.

모의 기록은 `receivedUnixMs`가 0입니다. 이 기록에 `--step-replay --seconds N`을 주면 0초부터 시작해 한 프레임에 1초씩 N회 진행합니다. N은 1~65,536입니다. 정수 초마다 최대 한 표본인 입력을 사용하세요. 한 번에 여러 표본이 도착하면 화면에 표시된 마지막 표본만 제출 기록에 남습니다. `--audit`으로 출력한 모의 제출 시각도 0이며 실제 운용 시간과 제출 지연 판정에서 제외됩니다.

`lv::ViewerRunOptions::OnSubmitted`는 새 장면의 그래픽 명령을 제출한 직후 뷰어 스레드에서 실행되는 선택적 `void()` 콜백입니다. 화면 표시와 GPU 작업 완료는 별도 시점입니다. 콜백 예외는 `CallbackFailure`로 실행을 종료합니다. C++ 헤더와 정적 라이브러리는 같은 빌드의 것을 쓰고 앱을 다시 빌드하세요.

### 공간 음향과 FFT

[Audio.h](../include/minvex/Audio.h)의 `AudioVoice`는 모노 PCM(−1~1, 8,000~192,000 Hz, 1~16,777,216개 표본)을 소유합니다. `Render`는 L/R 교차 배열을 덮어씁니다. `Pause(true)`이면 커서를 유지하고 무음을 씁니다. `Seek`의 단위는 프레임입니다. `Place`는 음원·청취자 위치(m), 오른쪽 방향과 0~1 이득을 받아 좌우 전력 합이 일정하도록 배분합니다. 1 m 이내에서 거리에 따른 감쇠가 없고, 그 밖에서는 진폭이 거리에 반비례합니다. `AnalyzeSpectrum`은 2~65,536 사이의 2의 거듭제곱 길이에 직사각 창 FFT를 적용합니다. 주파수는 인덱스 × `BinHz`이고 단측 진폭에 DC와 나이퀴스트 성분이 포함됩니다.

CPU SDK에서도 신호 생성과 분석을 사용할 수 있습니다. 네이티브 `AudioDevice::Open`은 음성 하나를 넘겨받아 재생합니다. 장치가 사용 중이거나 해당 표본율로 열 수 없을 때, 또는 CPU 전용 구성에서는 `false`를 반환합니다. 동시에 장치 하나만 열 수 있습니다. 같은 스레드에서 `Close`하거나 소멸시키세요. 닫힌 상태에서 `Place`, `Pause`, `Cursor`를 호출하면 `std::logic_error`가 발생합니다.

## 기능을 조합하는 방법

먼저 결과를 어디서 사용할지 정하면 필요한 모듈과 갱신 시점을 좁힐 수 있습니다. 동일한 `lv::Scene`을 파일로 저장하거나 서로 다른 호스트에서 그릴 수 있습니다.

| 만들려는 결과 | 구현 흐름 | 따라갈 코드 |
|---|---|---|
| 모델 파일 일괄 처리 | `AssetRegistry::LoadModel`로 입력을 읽고 불변 모델을 검사합니다. 버전 비교에는 `CompareModelVersions`를 연결합니다. 이 조합의 CMake 컴포넌트는 `assets model_comparison`입니다. | [Asset 로딩](#asset-로딩과-scene-구성) · [비교 API](#모델-버전-비교) |
| 여러 모델을 담은 편집용 장면 | 모델마다 객체를 만들고 바운드로 배치한 뒤 `SetUserKey`, `FrameScene`, `SaveScene`을 호출합니다. 다시 열면 저장한 키로 새 객체 ID를 찾습니다. | [CPU 장면 생성 예제](../examples/SdkConsumer/ComposeScene.cpp) · [사용자 키](#scene-사용자-키와-메타데이터) |
| 입력에 반응하는 움직임·효과 | 입력 콜백이 동작을 선택하고 프레임 콜백은 경과 시간으로 장면을 갱신합니다. 애니메이션·천·파티클을 직접 진행하는 항목은 해당 `ViewerRunOptions::Advance*`를 끕니다. | [입력과 갱신](../examples/QuickStart/Procedural.cpp) · [스키닝](../examples/QuickStart/Skinning.cpp) · [파티클](../examples/Particles/Main.cpp) |
| 전신의 충돌 줄이기 | `MakeHumanoidIK()` 또는 직접 만든 `FullBodyIK`에 장애물을 추가하고 `SetFullBodyIK()`로 등록합니다. | [전신 충돌 회피 IK](#전신-충돌-회피-ik) · [의자 예제](../examples/QuickStart/SeatedAgent.cpp) |
| 재생 중 손·발을 목표에 맞추기 | 애니메이션 갱신 후 `EvaluatePoseBeforeIK()`에서 목표를 정하고 `SetIKTargets()`를 호출합니다. 이어서 천을 갱신하면 옷과 몸이 같은 자세를 사용합니다. | [두 뼈 IK](#런타임-두-뼈-ik) · [손과 허벅지 접촉 예제](../examples/QuickStart/WardrobeScene.h) |
| 경로 탐색 결과를 3D로 재생 | `lv::Simulation`에서 이동 명령과 고정 틱을 처리하고 남은 경로와 운반차의 위치를 Scene에 반영합니다. | [항만 예제](../examples/QuickStart/RouteScene.h) · [시뮬레이션 API](#시뮬레이션-에이전트와-경로-탐색) · [공장 예제](../examples/QuickStart/Factory.cpp) |
| 물체의 운동과 충돌 거리 측정 | `lv::StepRigidBoxes`가 반환한 `Boxes`로 다음 틱을 진행합니다. 물체 ID별 자세를 갱신하고 `Contacts`에서 첫 충돌 시각을 구합니다. | [실험대와 물체](../examples/QuickStart/PhysicsLab.h) · [물리 실험](#물리-실험) |
| 기존 앱의 뷰포트 또는 오프스크린 이미지 | 호스트가 장치와 렌더 타깃을 소유합니다. 정지 화면은 로드 후 `Render`를 호출하고, 재생은 호스트 시간에 맞춰 `Update` 후 `Render`를 호출합니다. | [장면 캡처](../examples/QuickStart/SceneHandoff.cpp) · [Embedded 수명 계약](#embedded-runtime) |
| 브라우저와 네이티브 앱이 공유하는 장면 | 장면 초기화와 업데이트를 `Scene&`을 받는 C++ 코드에 두고 창의 입력이나 브라우저 메시지를 호스트에서 연결합니다. | [공유 장면](../examples/QuickStart/ProceduralScene.h) · [브라우저 진입점](../examples/QuickStart/WebScene.cpp) · [WebAssembly](#webassembly-binding) |

### 모델에서 장면을 만들고 다시 열기

`minvex_compose_scene`은 CPU 전용 SDK에서도 실행됩니다. 출력 경로 다음에 모델 경로를 한 개 이상 넘기면 원본 크기를 유지해 나란히 놓고 `item.1`, `item.2` 순서로 키를 붙입니다. 같은 원본 파일도 여러 객체로 배치할 수 있습니다. 16:9 정사영 카메라는 배치 전체의 바운드에 맞춥니다. 부모 출력 디렉터리는 미리 준비하세요. 편집한 장면을 옮길 때는 외부 모델과 텍스처의 상대 경로를 유지합니다.

```sh
cmake -S "<sdk>/share/minvex/examples/SdkConsumer" -B compose-build -G Ninja "-DCMAKE_PREFIX_PATH=<sdk>" -DCMAKE_BUILD_TYPE=Release -DCMAKE_TRY_COMPILE_CONFIGURATION=Release
cmake --build compose-build --target minvex_compose_scene
./compose-build/minvex_compose_scene parts.mvxscene.json "<sdk>/share/minvex/examples/assets/MaintenanceGearbox.glb" "<sdk>/share/minvex/examples/assets/MaintenanceGearboxAlt.glb"
```

Windows에서는 SDK와 같은 MSVC x64 Developer PowerShell에서 실행하고 실행 파일 이름에 `.exe`를 붙입니다. 네이티브 Quick Start의 `minvex_scene_handoff view parts.mvxscene.json 3`은 저장된 카메라로 세 프레임을 표시합니다. `capture parts.mvxscene.json parts.ppm`은 같은 장면을 640×360으로 그립니다. 파일을 입력하면 장면 자체를 열고, `create`가 만든 디렉터리를 입력하면 해당 예제의 UI와 이벤트도 연결합니다. [기어박스 배치 씬](../examples/assets/GearboxVariants.mvxscene.json) · [렌더 결과](../examples/QuickStart/reference/gearbox-variants.png)

## 작업별 예제 찾기

[대표 예제](#제품과-동작) · [조작과 판정 기준](#예제별-동작-기준) · [기능별 보조 예제](#기능별-보조-예제) · [설치 SDK에서 빌드](#설치-sdk의-추가-예제)

**C++로 실행**하려면 [첫 장면](#설치-sdk로-첫-장면-빌드) 또는 [추가 예제](#설치-sdk의-추가-예제)를 빌드합니다. **Editor에서 편집**하려면 [예시 프로젝트](#예시-프로젝트로-시작하기)를 만듭니다.

표는 설치 SDK의 타깃 이름을 사용합니다. 파일명은 소스의 `examples/assets` 또는 설치 SDK의 `share/minvex/examples/assets` 기준이며 실행할 때 경로를 포함하세요. 창을 여는 앱은 `minvex::viewer`를 연결합니다. 추가 모듈은 각 행에서 확인하세요.

**프레임 속도**는 C++ 예제에서 기본 60 FPS를 목표로 합니다. [예제 프리셋](../examples/ExampleQuality.h)은 Low·Medium·High 모두 `TargetFps`를 60으로 지정합니다. SDK의 `MakeQualityProfile(QualityPreset::Low)` 자체는 30 FPS입니다. `minvex_standalone`에서 `--quality`로 지정한 파일은 파일의 설정을 따르고 `--target-fps`를 함께 주면 명령줄 값이 우선합니다. `minvex_equipment`에서도 `--target-fps`를 쓸 수 있습니다. 값은 1~240이며 0은 소프트웨어 제한을 해제합니다. 정지 화면의 캐시 재사용, VSync, GPU 부하에 따라 초당 새로 그리는 장면 수는 달라집니다.

### 제품과 동작

| 하고 싶은 일 | 빌드 타깃과 소스 | 첫 공개 헤더 · 추가 타깃 | 실행 입력 |
|---|---|---|---|
| 카메라 제품 분해·색상 변경 또는 모델 열기 | `minvex_quickstart` · [Main.cpp](../examples/QuickStart/Main.cpp) | [Viewer.h](../include/minvex/Viewer.h) | 기본 장면에서 `E`·`C`. 외부 모델은 첫 인자로 경로 지정. `G`로 [프레임 간격](#실시간-그래프) 확인. `--frames 3`으로 자동 종료 |
| 온도 센서 기록 재생과 실시간 그래프 | `minvex_smart_stop` · [SmartStop.cpp](../examples/QuickStart/SmartStop.cpp) | [Ui.h](../include/minvex/Ui.h) · `minvex::rules` · `minvex::data_binding` · 교통·군중·온도장 모듈 | 기본은 동봉 기록 재생. `--live 수신.csv`로 실시간 입력, `G`로 그래프 전환. [연결 방법](#스마트-정류장과-온도-입력) |
| 로봇 암 수동 회전·자동 이송 | `minvex_quickstart_procedural` · [작업대](../examples/QuickStart/ProceduralScene.h) · [입력](../examples/QuickStart/Procedural.cpp) | [Scene.h](../include/minvex/Scene.h) · [Ui.h](../include/minvex/Ui.h) | `←`·`→`로 관절 회전, `G`로 이송. 물리 기반 제어는 [로봇 동역학](#로봇팔-작업-셀-시뮬레이션) 참조 |
| 두 본과 정점 가중치로 커넥터 변형 | `minvex_quickstart_skinning` · [스키닝](../examples/QuickStart/SkinningScene.h) · [재생](../examples/QuickStart/Skinning.cpp) | [Animation.h](../include/minvex/Animation.h) · [가중치와 클립](#파일-없이-스켈레탈-메시-만들기) | `0`·`1`·`2`로 0°·45°·90° 고정, `W`로 가중치 표시 |
| 야외 지형 만들기·두 점 측량 | `minvex_survey` · [Survey.cpp](../examples/QuickStart/Survey.cpp) | [Terrain.h](../include/minvex/Terrain.h) · [Environment.h](../include/minvex/Environment.h) | 인자 없이 고산 지형, 수치 확인은 `SurveySlope.csv --exercise` |
| 체형별 착장 A/B 비교·여유량·사이즈 선택 | `minvex_fitting` · [Fitting.cpp](../examples/QuickStart/Fitting.cpp) | [FitReview.h](../include/minvex/FitReview.h) · `minvex::fit_review` · [Ui.h](../include/minvex/Ui.h) | [피팅 조작](#의상-피팅-검수) · `--exercise --frames 3`으로 입력과 교체 재현 |
| 쿠페·바이크 조향과 추적 시점 | `minvex_vehicle_preview` · [조작](../examples/QuickStart/VehicleDemo.cpp) · [차체와 바퀴](../examples/QuickStart/VehicleModels.h) | [기구학과 카메라](../examples/QuickStart/VehicleScene.h) · `minvex::viewer` | 기본 쿠페, `--bike` 모터사이클. `WASD`·`Space`·`C` |
| 항만 운반차의 경로 탐색·우회 | `minvex_route` · [항만](../examples/QuickStart/RouteScene.h) · [입력](../examples/QuickStart/Route.cpp) | [Simulation.h](../include/minvex/Simulation.h) · `minvex::simulation` | 클릭으로 도착지 지정, `Space`로 출발, `G`·`B`로 통로 변경. [경로 판정](#항만-경로-탐색) |
| 낙하·충돌·마찰 실험 | `minvex_physics_lab` · [실험대](../examples/QuickStart/PhysicsLab.h) · [입력](../examples/QuickStart/PhysicsLab.cpp) | [Physics.h](../include/minvex/Physics.h) · `minvex::physics` | `Space`로 시작, `N`으로 한 틱 진행, `G`로 중력 전환. [측정 기준](#물리-실험) |
| 랙 배치와 전력·냉각 한도 | `minvex_rack` · [장면](../examples/QuickStart/RackScene.h) · [입력](../examples/QuickStart/Rack.cpp) | [TransformGizmo.h](../include/minvex/TransformGizmo.h) · `minvex::interaction` · `minvex::behavior` | `1`·`2`·`3`으로 베이 선택, `P`로 최대 부하, `F`로 전원 한 회선 차단. [키와 배포 파일](#서버-랙-배치) |
| 냉각 회로 정지와 복구 | `minvex_geometry_viewer` · [장면](../examples/QuickStart/GeometryScene.h) · [입력](../examples/QuickStart/GeometryViewer.cpp) | [Geometry.h](../include/minvex/Geometry.h) · `minvex::geometry` | `E`로 펌프 정지·재가동, `L`로 열 부하 변경. [냉각 회로와 부품 생성](#절차적-형상) |
| 데이터센터 전력과 배기 온도 | `minvex_datacenter` · [장면](../examples/QuickStart/DataCenterScene.h) · [입력](../examples/QuickStart/DataCenter.cpp) | [Timeline.h](../include/minvex/Timeline.h) · `minvex::timeline` · `minvex::visualization` · `minvex::interaction` · `minvex::behavior` | 랙 선택 후 `Space`로 재생해 선택한 랙과 최고 온도 지점 비교. [탐색과 입력 기록](#데이터센터) |
| 건물 태양광과 전력 수지 | `minvex_site` · [장면](../examples/QuickStart/SiteScene.h) · [입력](../examples/QuickStart/Site.cpp) | `minvex::architecture` · `minvex::gis` · `minvex::exchange` | `C`로 날씨 변경, `E`로 차량 충전, `B`로 배터리 전환. [건축과 지도](#건축과-지도) |
| 도시 교통과 온도장 | `minvex_lab` · [장면](../examples/QuickStart/LabScene.h) · [입력](../examples/QuickStart/Lab.cpp) | `minvex::traffic` · `minvex::crowd` · `minvex::volume` · `minvex::field` · `minvex::audio` | `C`로 시점 전환, `N`으로 다음 시각, `V`로 온도장 전환, `E`로 단면 표시. [조작과 데이터](#교차로와-온도장) |

**검증 도구**는 별도 창 없이 동작 전후를 캡처합니다. [`minvex_scene_check`](../examples/QuickStart/SceneCheck.cpp)에 출력 폴더를 지정하면 [PNG와 JSON 보고서](#장면-설계와-검증)를 만듭니다. [EmbeddedRenderer.h](../include/minvex/EmbeddedRenderer.h)와 `minvex::embedded`, `minvex::fit_review`를 사용합니다. `minvex::simulation`이 있으면 경로 탐색을, `minvex::physics`가 있으면 물리 실험을 포함합니다. 소스에서 두 옵션은 각각 `MINVEX_BUILD_SIMULATION`, `MINVEX_BUILD_PHYSICS`입니다. `MINVEX_BUILD_PLUGINS`가 켜져 있으면 서버 랙, 냉각 모듈, 데이터센터와 지도 위 건물도 검사합니다. 플러그인과 Simulation을 모두 켜면 교차로와 온도장을 포함합니다.

### 예제별 동작 기준

`--exercise`는 뷰어에서 입력을 재현하고 결과를 검사합니다. 표의 수치는 **동봉한 예제의 기대값**입니다. 모델이나 단위를 바꾸면 기준값도 다시 정하세요.

| 실행 파일과 인자 | 확인하는 동작 | 예제의 판정 기준 |
|---|---|---|
| `minvex_quickstart --exercise` | `Space` → `E` → `C` → `R` | 회전을 멈추고 분해한 뒤 외장을 황토색으로 변경. 초기화 시 조립·색상·회전 복원 |
| `minvex_quickstart_procedural --exercise` | `G`로 A → B, 다시 `G`로 B → A 이송 | 각 방향에서 2초에 이송 중, 4초에 도착 |
| `minvex_quickstart_skinning --exercise` | 고정 각도·가중치 표시·재생·정지 | 0°·45°·90° 자세, `W`로 가중치 표시와 재질 복원, 정지 시 첫 자세 |
| `minvex_survey --exercise` | 지도에서 등고선을 켜고 호수를 숨긴 뒤 측정·복원 | 수평 거리 20 m, 절대 오차 0.001 m 미만. 측정점을 지운 뒤 수면과 원근 복원 |
| `minvex_fitting --exercise --frames 3` | 네 가지 체형 치수 입력, A에 복사, B의 다섯 부위 착용과 세 가지 동작 전환 | 입력값 96.5·82·98·42cm, Low 1280×720에서 치수선 3개와 UI 표시. 카메라를 돌려도 선택 유지, B를 편집해도 A 유지 |
| `minvex_vehicle_preview --exercise`와 `minvex_vehicle_preview --bike --exercise` | 전진·추적 시점·제동·초기화 | 가속 1초 후 전방 속도 0.5 m/s 초과. 1.25초 제동 후 전방 속도의 절댓값은 제동 전의 30% 미만 |
| `minvex_route --exercise` | 주행 중 중앙 통로 차단, 우회로 차단과 재개방 | 1초 주행 후 남은 우회 거리 약 18.071 m. 양쪽 차단 시 `Unreachable`, 재개방 후 `Arrived` |
| `minvex_physics_lab --exercise` | 기본 중력과 절반 중력으로 낙하·충돌·마찰 비교 | 첫 낙하 시간 약 0.504 s와 0.713 s. 두 조건 모두 [운동량 오차](#물리-실험) 0.0001 kg·m/s 미만 |

### 기능별 보조 예제

[보조 예제 빌드](#보조-예제-빌드)에서 필요한 타깃을 추가하세요. 창 없이 실행하는 `SdkConsumer` 예제는 별도로 구성합니다.

<details>
<summary>파일과 조립 검사, 설비와 시뮬레이션, 인체와 의상 예제 및 판정 기준 보기</summary>

[파일과 조립 검사](#파일과-조립-검사) · [설비와 시뮬레이션](#설비와-시뮬레이션) · [인체와 의상](#인체와-의상) · [보조 예제의 동작 기준](#보조-예제의-동작-기준)

#### 파일과 조립 검사

| 하고 싶은 일 | 빌드 타깃과 소스 | 첫 공개 헤더 · 추가 타깃 | 실행 입력 |
|---|---|---|---|
| 창 없이 GLB 검사 | `minvex_sdk_cpu` · [Cpu.cpp](../examples/SdkConsumer/Cpu.cpp) | [Asset.h](../include/minvex/Asset.h) · 모델 로드·검사는 `minvex::assets` | 모델 경로와 출력 디렉터리. SdkConsumer에서 빌드 |
| 창 없이 모델을 배치해 장면 저장 | `minvex_compose_scene` · [ComposeScene.cpp](../examples/SdkConsumer/ComposeScene.cpp) | [Viewer.h](../include/minvex/Viewer.h) · `minvex::viewer` | 출력 `.mvxscene.json` 경로, 모델 경로 한 개 이상. SdkConsumer에서 빌드 |
| GLB 정비 매뉴얼·부품 분해 | `minvex_maintenance` · [Maintenance.cpp](../examples/QuickStart/Maintenance.cpp) | [Viewer.h](../include/minvex/Viewer.h) · [Ui.h](../include/minvex/Ui.h) | `MaintenanceGearbox.glb`, 대체 모델은 `--replacement`로 지정 |
| 조립 부품 선택·측정 | `minvex_inspection_viewer` · [Inspection.cpp](../examples/QuickStart/Inspection.cpp) | [Inspection.h](../include/minvex/Inspection.h) · `minvex::inspection` | `SharedBox.glb` |
| 제품 옵션 적용 | `minvex_product_viewer` · [Product.cpp](../examples/QuickStart/Product.cpp) | [ProductConfigurator.h](../include/minvex/ProductConfigurator.h) · `minvex::product_configurator` | `AccessoryStand.mvxcatalog.json` |
| 장착 부품 표면 교차 검사 | `minvex_product_viewer` · [Product.cpp](../examples/QuickStart/Product.cpp) | [Inspection.h](../include/minvex/Inspection.h) · `minvex::inspection` | `GearboxInterference.mvxcatalog.json --inspect --part sensor clear` |
| 모델 두 버전 비교 | `minvex_comparison_viewer` · [Comparison.cpp](../examples/QuickStart/Comparison.cpp) | [ModelComparison.h](../include/minvex/ModelComparison.h) · `minvex::model_comparison` | `MaintenanceGearbox.glb`, 이어서 `MaintenanceGearboxAlt.glb` |
| 장면 저장·다른 호스트에서 렌더링 | `minvex_scene_handoff` · [SceneHandoff.cpp](../examples/QuickStart/SceneHandoff.cpp) | [SceneIO.h](../include/minvex/SceneIO.h) · [EmbeddedRenderer.h](../include/minvex/EmbeddedRenderer.h) · `minvex::scene_io` · `minvex::embedded` | [장면 만들기·열기·캡처](#standaloneembeddededitor-사이의-장면-교환) |
| 굽힘 전후의 두 자세 캡처 | `minvex_quickstart_capture` · [FrameCapture.cpp](../examples/QuickStart/FrameCapture.cpp) | [EmbeddedRenderer.h](../include/minvex/EmbeddedRenderer.h) · `minvex::embedded` | 작업 디렉터리에 `straight.ppm`·`bent.ppm` 저장 |

#### 설비와 시뮬레이션

| 하고 싶은 일 | 빌드 타깃과 소스 | 첫 공개 헤더 · 추가 타깃 | 실행 입력 |
|---|---|---|---|
| 설비의 관절·센서 기록 재생 | `minvex_robot_replay` · [RobotReplay.cpp](../examples/QuickStart/RobotReplay.cpp) | [RobotReplay.h](../include/minvex/RobotReplay.h) · `minvex::robot_replay` | `RobotArm.mvxreplay.json` |
| 로봇 관절·접촉 동역학 | `minvex_robot_workcell` · [RobotWorkcell.cpp](../examples/QuickStart/RobotWorkcell.cpp) | [RobotSimulation.h](../include/minvex/RobotSimulation.h) · `minvex::robotics` | `RobotWorkcell.xml` · MuJoCo 4.1.0과 `MINVEX_BUILD_ROBOTICS=ON` |
| 자동차·모터사이클 접지·현가장치·미끄럼 | `minvex_vehicle_demo` · [VehicleDemo.cpp](../examples/QuickStart/VehicleDemo.cpp) | [VehicleSimulation.h](../include/minvex/VehicleSimulation.h) · `minvex::vehicle` | 기본 쿠페, `--bike` 모터사이클. [MuJoCo 설정](#차량-주행-시뮬레이션) |
| 로봇의 경로·장애물 / 보행 후 착석 | `minvex_factory` · [Factory.cpp](../examples/QuickStart/Factory.cpp) / `minvex_seated_agent` · [SeatedAgent.cpp](../examples/QuickStart/SeatedAgent.cpp) | [Simulation.h](../include/minvex/Simulation.h) · `minvex::simulation` · 착석은 `minvex::fit_review`도 필요 | 공장은 인자 없이 실행. 착석은 [동작 팩과 모듈](#에이전트-착석과-의상-검수) 참조 |
| 상자 적재·중력 미리보기 | `minvex_load_planning` · [LoadPlanning.cpp](../examples/QuickStart/LoadPlanning.cpp) | [Physics.h](../include/minvex/Physics.h) · `minvex::physics` | `--exercise`. `physics` 컴포넌트 필요 |

#### 인체와 의상

| 하고 싶은 일 | 빌드 타깃과 소스 | 첫 공개 헤더 · 추가 타깃 | 실행 입력 |
|---|---|---|---|
| 한 캐릭터의 의상·성별·동작 선택 | `minvex_wardrobe_fitting` · [WardrobeFitting.cpp](../examples/QuickStart/WardrobeFitting.cpp) | `minvex::viewer` · `minvex::scene_io` · [Garment.h](../include/minvex/Garment.h) | 버튼으로 제자리 걷기·달리기·앉기와 착장 교체. `--precise`로 정밀 천 접촉 |
| 인체 착장 비교 / 접촉 검사 | `minvex_wardrobe` · [Wardrobe.cpp](../examples/QuickStart/Wardrobe.cpp) / `minvex_fit_review` · [FitReview.cpp](../examples/QuickStart/FitReview.cpp) | [Garment.h](../include/minvex/Garment.h) · [FitReview.h](../include/minvex/FitReview.h) · 검수는 `minvex::fit_review` · `minvex::embedded` | 각각 `--showcase` / `--sizes S L`. 동봉한 의상 사용 |
| 바람과 몸의 움직임에 반응하는 천 | `minvex_cloth` · [Cloth.cpp](../examples/QuickStart/Cloth.cpp) | [Cloth.h](../include/minvex/Cloth.h) · [Scene.h](../include/minvex/Scene.h) | 인자 없이 실행. W로 바람 전환 |
| FBX 인체 동작 재생 | `minvex_human_motion` · [HumanMotion.cpp](../examples/QuickStart/HumanMotion.cpp) | [HumanAnimation.h](../include/minvex/HumanAnimation.h) | `MINVEX_HUMAN_ANIMATION_DIR`에 로컬 FBX 팩 지정 |
| 착장 정면·측면과 원단 비교 | `minvex_wardrobe_capture` · [WardrobeCapture.cpp](../examples/QuickStart/WardrobeCapture.cpp) | [Garment.h](../include/minvex/Garment.h) · `minvex::embedded` · `minvex::scene_io` | [기본 캡처와 `--compare` 등](#후디와-와이드진-quick-start) |

소스 루트에서 설비 재생과 피팅 검수의 **빌드 타깃**은 각각 `minvex_robot_replay_viewer`, `minvex_fit_review_viewer`입니다. 실행 파일 이름은 표와 같습니다. `SdkConsumer`와 `QuickStart`는 [각각 구성](#빌드와-실행)할 수 있습니다.

#### 보조 예제의 동작 기준

입력 파일이 필요하면 예제의 `assets` 디렉터리에서 실행하거나 파일 경로를 지정하세요.

| 실행 파일과 인자 | 확인하는 동작 | 예제의 판정 기준 |
|---|---|---|
| `minvex_survey SurveySlope.csv --exercise` | 원근·정사영에서 같은 경사면의 두 점을 선택 | 수평 5 m, 고도 차 +12 m, 직선 13 m. 각각 절대 오차 0.0001 m 미만 |
| `minvex_maintenance MaintenanceGearbox.glb --replacement MaintenanceGearboxAlt.glb --exercise` | 분해 도중 역전하고 부품 순서가 다른 모델로 교체 | 마지막 단계 3에 도달하고 단계 0으로 복귀. 두 모델을 전환할 때 카메라 행렬 유지 |
| `minvex_load_planning --exercise` | 기울어진 상자의 낙하를 미리 본 뒤 취소·적용 | 적용 전의 배치 유지. 최종 받침 위 상자 중심의 Y좌표는 1.15 m에서 오차 0.003 m 미만 |
| `minvex_factory --exercise` | 이동 경로에 장애물을 추가하고 다시 제거 | 추가 후 240틱에서 `Blocked`와 `Transient`, 제거 후 180틱에서 `Arrived` |
| `minvex_vehicle_demo VehicleCar.xml --exercise` | 1초 가속 후 1.25초 제동 | 가속 후 차체 기준 전방 속도 0.5 m/s 초과. 제동 후 전방 속도의 절댓값은 가속 종료 시점의 30% 미만. [MuJoCo 필요](#차량-주행-시뮬레이션) |
| `minvex_seated_agent --exercise` | 보행·무릎 굽힘·착석과 천 접촉 검사 | 인체 관통 최대 20 mm, 상하의 교차 0쌍, 좌판 관통 최대 1 mm. [FBX 준비 및 CSV 결과](#에이전트-착석과-의상-검수) |

</details>

## 모듈별 주요 API

| 모듈 / 헤더 | 주요 타입·함수 |
|---|---|
| **ui** · [Ui.h](../include/minvex/Ui.h) | `UiCanvas`, `UiElement`, `UiLayout/UiContainer/UiLayoutBox`, `UiStyle`, `UiTextStyle/UiTextRun`, `UiNumberInput/UiNumberValue`, `UiGraphOptions`, `UiHistoryState`, `UiInput`, `UiFont`. `Add/Set/Get/SetRuntimeText`, [`SetRuntimeGraph/UpdateGraphOptions/PushGraphSample/PushGraphSamples`](#실시간-그래프), `GetNumberInput/SetNumberInputValue`, `ResolveLayout/SetScroll`, `BeginEdit/CommitEdit/CancelEdit`, `Undo/Redo/History`, `ProcessInput/PollActivations`, `Fonts`, `SetFontDirectory`, `Save/Load`, `Rasterize` |
| **core** · [Math.h](../include/minvex/Math.h), [Mesh.h](../include/minvex/Mesh.h) | `Vec3`, `Quaternion`, `Mat4`, `Transform`, `Bounds`, `MeshData`, `MakeCube()`, `DecomposeTRS()`. 생성 헤더 `Version.h`의 `Version`, `BuildInfo`, `GetBuildInfo()` |
| **assets** · [Asset.h](../include/minvex/Asset.h), [AssetLoading.h](../include/minvex/AssetLoading.h) | `ModelHandle`, `MorphTarget`, `MaterialAsset`, `ShadingModel`, `ImportSettings`, `ImporterRegistry`, `AssetRegistry::LoadModel/PrepareModel/ReimportModel`, `InspectModel()`, `ValidateModel()`, `CopyModelToProject()`, `AssetLoader`, `AssetHotReload` |
| **assets** · [Human.h](../include/minvex/Human.h) | `HumanPreset`, `HumanMeasurements`, `HumanBody`, `MakeHumanModel()`. `Scene::SetHumanMeasurements()`로 개별 인스턴스 갱신 |
| **assets** · [HumanAnimation.h](../include/minvex/HumanAnimation.h) | `HumanAnimationPackHandle`, `LoadHumanAnimationPack()`, `WithHumanAnimations()`. 클립이 없는 호환 인체에 FBX 모션을 리타기팅 |
| **scene** · [Scene.h](../include/minvex/Scene.h) | `Scene`, `ObjectId`, `Camera`, `AmbientLight`, `DirectionalLight`, `PointLight`, `SpotLight`, `RectLight`, `LocalShadowSettings`. `AddModel()`, `CreateObject()`, `SetParent()`, `SetTransform()`, `SetModel()`, `GetMaterial/SetMaterial/ResetMaterial`, `GetAnimation()`, `UpdateAnimations()`, `SceneAnimationEvent`, `PollAnimationEvents/DispatchAnimationEvents()` |
| **scene** · [Particles.h](../include/minvex/Particles.h) | `ParticleEffectHandle`, `ParticleEmitter`, `ParticleEventRoute`, `ParticleGeometry`, `ParticleSimulation`, `ParticleModuleGraph`, `ParticleSprite`. `MakeParticleEffect()`, `LoadParticleTexture()`, `Scene::SetParticleEffect/GetParticleEffect/SeekParticles/UpdateParticles`, `PollParticleEvents/ParticleCount/CollectParticleSprites` |
| **animation** · [Animation.h](../include/minvex/Animation.h) | `SkeletonAsset`, `SkinAsset`, `PoseAsset`, `PoseBuffer`, `PoseChannels`, [`TwoBoneIKTarget`·`SolveTwoBoneIK()`·`SetIKTargets()`](#런타임-두-뼈-ik), [`FullBodyIK`·`SolveFullBodyIK()`·`MakeHumanoidIK()`](#전신-충돌-회피-ik), `AdditivePose/AdditiveAnimationState`, `AnimationClip`, `AnimationEvent/AnimationEventTrack/AnimationEventOccurrence`, `AnimationBlendState`, `BlendTreeDesc/BlendTreeAsset/BlendTreeState`, `MorphTrack`, `MorphPose`, `AnimationPlayer`. `EvaluateAnimation()`, `BlendPoses()`, `ComposePose()`, `CreateBlendTree()`, `EvaluateBlendWeights/EvaluateBlendTree()`, `Play/PlayBlendTree()`, `CrossFade()`, `SetBlendParameter()`, `Seek/SeekBlendTree()`, `EvaluatePose/Evaluate()`, `SetAdditiveAnimation()`, `MakeAdditivePose/ApplyAdditivePose()`, `CapturePose()` |
| **scene_io** · [SceneIO.h](../include/minvex/SceneIO.h), [PoseIO.h](../include/minvex/PoseIO.h) | `SceneArchive`, `SaveScene(scene, path, library={})`, `LoadScene(path, registry)`, `SavePose(pose, skeleton, path)`, `LoadPose(path, skeleton)` |
| **viewer** · [Viewer.h](../include/minvex/Viewer.h) | `ViewerOptions`, `ModelOptions`, `ViewerRunOptions`, `Viewer`. `AddModel()`, `AddModelAsync()`, `GetAssetLoad()`, `CommitModelLoad()`, `SetHotReload()`, `SetCamera()`, `ProcessInput()`, `PickObject()`, `SetMaterial/ResetMaterial`, `SetQuality()`, `CrossFadeAnimation()`, `PlayBlendTree/SetBlendParameter/SeekBlendTree`, `SetAdditiveAnimation/SetAdditiveWeight/SetAdditiveMask/SeekAdditive/ClearAdditiveAnimation`, `GetScene()`, `Run()` |
| **embedded** · [EmbeddedRenderer.h](../include/minvex/EmbeddedRenderer.h) | `HostGraphicsContext`, `HostRenderTarget`, `EmbeddedFrameOptions`, `EmbeddedRenderer`. `Initialize()`, `Update()`, `Render()`, `WaitIdle()`, `DetachTarget()`, `Shutdown()` |
| **editor_document** · [EditorDocument.h](../include/minvex/EditorDocument.h) | `EditorDocument`는 Editor의 Scene·선택·미저장 상태 관리 모델. `OpenModel()`, `Open()`, `Save()`, `ImportModel()`, `PlaceModel()`, `SetModel()`, `SetWorldTransform()`, `SetMaterial/ResetMaterial`, `CrossFadeAnimation()`, `PlayBlendTree/SetBlendParameter/SeekBlendTree`, `SetAdditiveAnimation/SetAdditiveWeight/SetAdditiveMask/SeekAdditive/ClearAdditiveAnimation`, `BeginEdit/CommitEdit/CancelEdit`, `Undo/Redo`, `ClearUndoHistory()`, `SetMorphWeights/ClearMorphWeights` |
| **quality** · [Quality.h](../include/minvex/Quality.h) | `QualityPreset`, `QualityProfile`, `QualityOverrides`, `QualityCapabilities`, `QualityState`. `MakeQualityProfile()`, `ExpandQuality()`, `ResolveQuality()`, `SaveQuality()`, `LoadQuality()` |
| **telemetry** · [SystemInfo.h](../include/minvex/SystemInfo.h), [Telemetry.h](../include/minvex/Telemetry.h) | `HardwareInfo`, `MetricStatus`, `TelemetrySnapshot`. `SystemInfo::QueryHardware()`, `SystemMonitor::Sample()`, `FrameMonitor`, `EstimateQualityResources()`, `RecommendQuality()`, `SaveTelemetry()` |
| **animation** · [Skeleton.h](../include/minvex/Skeleton.h) | `JointId`, `SkeletonJoint`, `SkeletonAsset`, `SkeletonSocket`, `SharedSkeletonAsset`, `SharedSkeletonHandle`, `SkeletonBinding`. `CreateSharedSkeleton()`, `FindSkeletonJoint()`, `BindSkeleton()` |
| **optimization** · [Optimization.h](../include/minvex/Optimization.h) | `OptimizeMesh()`, `AnalyzeMeshLocality()`, `GenerateMeshLods()`, `SelectMeshLod()`, `TextureMipBytes()`, `OptimizationStatistics` |
| **debug** · [Debug.h](../include/minvex/Debug.h) | `DebugView`, `DebugOptions`, `DebugDraw`, `RenderDebugInfo`. `InspectBoneInfluences()`, `InspectJoint()`, Viewer/Embedded의 `SetDebugOptions/SetDebugDraw/GetRenderDebugInfo()` |
| **core** · [Result.h](../include/minvex/Result.h) | `Result<T>`, `Error`, `ErrorCode`. 실패 원인·힌트·입력 경로 전달 |

## 화면 UI

[Ui.h](../include/minvex/Ui.h)의 `UiCanvas`는 Scene과 독립된 화면 overlay임. `minvex::ui`로 CPU 작성·저장·native text raster를 사용하고 `Viewer::GetUi()` 또는 `EmbeddedRenderer::GetUi()`로 3D 위에 합성함. Windows는 DirectWrite, macOS는 Core Text로 텍스트를 표시함. Python/Web UI binding은 제공하지 않음.

```cpp
lv::Viewer viewer;
auto& ui = viewer.GetUi();
// 폴더 생성은 명시적이며 Viewer 생성 자체는 파일을 만들지 않음.
auto folder = ui.SetFontDirectory("Font", true);
lv::UiElement button;
button.Kind = lv::UiKind::Button;
button.Text = "Open model";
button.Layout = {24, 24, 220, 56};
button.Typography.Horizontal = lv::UiAlign::Center;
button.Normal.Fill.fill({.2f, .35f, .8f, 1});
button.Normal.Radius.fill(12);
button.Hover = button.Normal;
button.Hover->Fill.fill({.3f, .5f, 1, 1});
auto added = ui.Add(button); // Result<UiId> 확인 후 Value() 사용
lv::ViewerRunOptions run;
run.OnFrame = [](lv::Viewer& v, const lv::ViewerFrameInfo&) {
    auto events = v.GetUi().PollActivations();
    if (events) { for (auto id : events.Value()) { /* id에 대응하는 Host 동작 */ } }
};
// viewer.Run(run)의 Result도 확인함.
```

| API / 타입 | 계약 |
|---|---|
| `Add / Set / Get / Elements / Remove / Clear` | 텍스트·버튼·패널·숫자 필드 작성, 독립 복사본 조회. Set은 ID를 유지하고 전체 description을 교체함. Add는 입력의 ID를 무시함. 실패한 검증/로드는 기존 요소를 유지함 |
| `SetRuntimeText(id, text)` | `Text`/`Button`의 표시 문자열과 `Hug` 측정을 plain text로 덮어씀. 문자열은 복사되며 최대 16,384바이트의 NUL 없는 UTF-8을 허용함. 빈 문자열은 문구를 숨기고 `std::nullopt`는 authored `Text`/`Runs`를 복원함 |
| `UiElement::BindingKey / FindByBindingKey(key)` | 선택적이며 캔버스 내에서 고유한 대소문자 구분 UTF-8 키. 최대 128바이트이며 NUL은 허용되지 않음. 빈 키는 바인딩 없음. 조회 결과는 현재 `UiId`이며 없는 키는 `NoUi`. 중복 작성·편집·로드는 전체 변경을 거부함 |
| `UiLayout` | 좌상단 원점 logical pixel. 절대 배치에서 pivot 위치 = 부모 content 크기 × anchor + X/Y. 루트의 부모 영역은 viewport임. Width/Height·Fixed/Fill/Hug·Min/Max·Flex, pivot·회전 radians·ScaleX/Y·형제 Z 지원. 부모의 affine transform을 상속함 |
| `Parent / UiContainer` | 부모 Panel의 Row·Column·균등 Grid·Absolute, L/T/R/B padding, gap, justify·cross align, Visible/Clip/Scroll overflow. 부모 삭제는 subtree 삭제임. cycle·없는/비 Panel 부모·깊이 초과를 거부함 |
| `ResolveLayout / SetScroll` | authored 값을 바꾸지 않는 paint 순서의 `UiLayoutBox` 복사본. 최종 크기·local→viewport 2D affine matrix·content extent·실제 scroll·상속된 Visible/Enabled를 제공함. 스크롤은 런타임 상태이며 저장/Undo 대상이 아님 |
| `UiStyle` | sRGB RGBA 색상, TL/TR/BR/BL의 4색 bilinear gradient·개별 radius, 안쪽 border, 부드러운 shadow, 요소 전체 Opacity. radius는 렌더링 시 짧은 변의 절반으로 제한함 |
| `UiTextStyle / UiTextRun` | OS 기본 font, Family/FontFile, Size·Weight·Italic·Underline·StrikeThrough·Wrap·LineHeight·LetterSpacing·align·Padding. `Runs`가 있으면 run Text를 이어 붙여 표시하고 기존 Text는 표시하지 않음. run별 선택적 font·size·weight·color·장식·자간 override는 나머지 속성을 상속함. 넘친 글자는 content box에서 잘림. IME/caret 편집은 제공하지 않음 |
| 상태별 style | `Hover / Pressed / Focused / Disabled`는 선택적 **완전 교체**임. 우선순위 disabled → pressed/captured → hover → focused → normal. 값이 없는 상태는 다음 가능한 style을 사용함 |
| `Clip / Visible / Enabled / BlocksInput` | clip은 viewport logical rectangle이며 글자·도형·그림자·hit test에 적용함. disabled 버튼은 입력을 차단하지만 활성화하지 않음. BlocksInput=false인 요소는 입력을 통과시킴 |
| `ProcessInput / PollActivations` | 계층 paint 순서·ancestor clip·동일 affine transform으로 rounded hit-test. 같은 버튼에서 down/release해야 활성화함. Cancel/삭제/상위 비활성화는 capture를 해제함. Tab/Shift+Tab으로 버튼과 숫자 필드에 생성 순서대로 포커스를 이동하고 Enter/Space로 포커스된 버튼을 활성화함. ScrollX/Y는 logical pixel delta(오른쪽/아래 양수)이며 가장 안쪽 scroll ancestor부터 처리함 |
| `SetFontDirectory / FontDirectory / Fonts / RefreshFonts` | Font 폴더는 기본 CWD/Font이며 create=true로 생성 가능. `Fonts()`는 OS와 폴더의 TTF/OTF/TTC family를 조회하고 `Fonts(false)`는 폴더만 조회함. FontFile은 폴더 상대 경로이며 경로 탈출을 거부함. 파일을 바꾼 뒤 RefreshFonts를 명시적으로 호출함 |
| `Save / Load` | `Minvex.UI` reader v1~v4, 권장 `.mvxui.json`, atomic 저장. 바인딩 키가 있는 문서는 v4, 숫자 필드가 있는 문서는 v3, 그 외에는 v2로 저장함. 계층·배치·rich run·숫자 필드 설정·상대 FontDirectory를 저장함. Load는 전체 검증 후 ID/parent를 재매핑하고 입력을 초기화함. 성공한 Save/Load는 현재 상태를 clean으로 표시함. Load 자체도 Undo 가능함. UI는 별도 파일로 저장함 |
| `BeginEdit / CommitEdit / CancelEdit` | 여러 속성/요소 변경을 하나의 Undo로 묶거나 시작 상태로 취소함. 중첩 편집을 지원하지 않으며 활성 편집 중 Save/Load/Undo/Redo/ClearHistory는 InvalidState임. 빈 묶음은 이력을 추가하지 않음 |
| `Undo / Redo / History / ClearHistory` | UI 전용 content snapshot과 dirty/saved 상태를 복원함. History는 CanUndo/CanRedo/Editing/Dirty와 이력 수를 반환함. no-op·검증 실패는 redo를 지우지 않으며 새 성공 편집은 redo를 지움. ClearHistory는 content·dirty를 유지함 |
| `Rasterize` | native shaping, top-left origin의 premultiplied sRGB RGBA8 복사본. UI 변경·DPI·resize 때만 viewer bitmap을 갱신하고 Scene 품질 축소 뒤의 full-resolution pass에서 합성함. UI 합성 자원은 telemetry와 render debugger에 포함함 |

모든 canvas 수정·조회·저장·로드·입력·raster는 생성 스레드에서 호출함. `Revision / Focused / Empty`는 owner thread 전용의 unchecked query임. GetUi는 소유자의 수명 동안만 유효한 참조이며 Viewer/Embedded의 thread-safe 예외에 포함하지 않음. 독립 `UiCanvas`는 GPU 없이 Windows/macOS native text를 생성할 수 있음. 다른 플랫폼의 native font/text는 `UnsupportedFeature`임.

`SetRuntimeText`는 편집 트랜잭션 중에도 호출할 수 있습니다. 런타임 문자열은 `Get`/`Elements`, 저장 파일, Undo/Redo 및 dirty 상태에서 제외됩니다. 편집 이력의 이동 후에도 동일한 텍스트/버튼 ID가 남아 있으면 표시값이 유지됩니다. 요소가 삭제되거나 텍스트·버튼 이외의 종류로 바뀌면 덮어쓰기가 해제됩니다. 같은 값을 다시 전달하면 `Revision`을 유지합니다. 없는 ID는 `InvalidHandle`, 텍스트·버튼 이외의 요소나 잘못된 문자열은 `InvalidArgument`, 다른 스레드의 호출은 `WrongThread`를 반환합니다.

### 숫자 입력

`UiKind::NumberInput`에 `UiElement::Number`를 지정합니다. `InitialValue`, `Minimum`, `Maximum`은 선택적이고 유한한 `double`입니다. 범위에는 양쪽 경곗값이 포함됩니다. `Text`는 빈 상태의 안내 문구이고, `Unit`은 최대 64 UTF-8 바이트의 표시 접미사입니다. 필드는 단일 행으로 표시되며 숫자 뒤에 단위를 붙입니다.

```cpp
lv::UiElement field;
field.Kind = lv::UiKind::NumberInput;
field.Text = "Enter chest width";
field.Number = lv::UiNumberInput{std::nullopt, 20.0, 90.0, "cm"};
const auto added = viewer.GetUi().Add(field);
if (added) {
    const auto measurement = viewer.GetUi().GetNumberInput(added.Value());
    if (measurement && measurement.Value().Value) {
        const double widthCm = *measurement.Value().Value;
        // Update the fit calculation using widthCm.
    }
}
```

`GetNumberInput()`은 단위를 뺀 입력 문자열의 복사본과 `UiNumberState`를 반환합니다. 빈 문자열은 `Empty`, 소수 표기 미완성이나 범위 초과는 `Invalid`, 범위 안의 수는 `Valid`입니다. `Value`는 `Valid`일 때만 있으며 0도 유효한 값으로 표현합니다. `SetNumberInputValue(id, std::nullopt)`는 빈 상태를 설정합니다. 잘못된 수나 다른 종류의 요소는 `InvalidArgument`, 없는 ID는 `InvalidHandle`, 다른 스레드 호출은 `WrongThread`입니다. 설정 오류가 나면 기존 입력을 유지합니다.

포커스된 필드는 ASCII 숫자, 맨 앞의 음수 부호, 소수점 `.`을 최대 384자로 받습니다. 글자는 끝에 추가합니다. Backspace는 마지막 글자를 지우고 Delete는 전체를 비웁니다. Ctrl+A 또는 Command+A 뒤에 입력하면 전체를 교체합니다. Escape는 현재 값을 유지하고 포커스를 해제합니다. 숫자 입력은 버튼 활성화 큐와 별개입니다. Embedded Host는 문자와 편집 키를 `UiInputType::Character`, `Backspace`, `ClearNumber`, `SelectAll`, `Dismiss`로 전달할 수 있습니다.

숫자 필드의 ID가 유지되면 실행 중 입력값도 유지됩니다. 이 값은 저장·편집 이력·변경 여부에 영향을 주지 않습니다. 문서에는 단위·범위·초깃값을 저장하고, 다시 열면 초깃값부터 시작합니다. 숫자 필드는 UI v3 이상이 필요합니다.

UI는 이전 CPU bitmap을 보관하고 요소·상태·변환·상위 clip의 변경 영역을 갱신함. 이동·삭제 전의 영역도 지운 뒤 겹치는 요소를 paint 순서대로 다시 그리며, 정적 UI는 bitmap을 재사용함. 첫 raster·DPI/viewport 변경·Font 폴더 변경·`RefreshFonts()`는 전체를 다시 그림. 실패한 raster는 보관된 이미지를 부분 갱신하지 않으며 반환한 pixel 배열은 독립 복사본임.

canvas별 bitmap과 변경 판정 데이터의 추정 보관량은 32 MiB로 제한함. 이 예산을 넘는 화면은 전체 raster로 처리하고 캐시를 보관하지 않음. 작업 중 복사본·native text·GPU 자원은 이 예산에 포함하지 않음. 여러 요소가 함께 바뀌거나 스크롤·재배치로 변경 영역이 커지면 비용도 커질 수 있음. 갱신 빈도와 요소 수는 대상 기기에서 측정해 정하며, 요소 수 한도는 프레임 성능을 보장하는 한도가 아님.



GPU 합성은 같은 크기의 overlay texture와 staging buffer를 재사용하고 변경된 bitmap을 전송함. 전송은 현재 전체 bitmap 단위이며 row alignment에 따른 padding을 포함함. GPU 논리 buffer 비용·render debugger에는 UI upload staging이 포함됨.

한도는 canvas당 512 요소, 요소당 UTF-8 텍스트 16,384 bytes, 이름/family 256 bytes, activation 1,024개, UI JSON 8 MiB, Font 폴더 검색 128개 파일·파일당 64 MiB임. 요소 크기는 축당 1..2048 logical pixels, scale .01..16, font size 1..256, line height .5..4, letter spacing -32..128, shadow blur 0..128, border 0..1024임. Padding은 글자 content 영역을 남겨야 함. raster/output UI 크기는 축당 1..4096 framebuffer pixels, DPI scale .25..4이며 element text bitmap도 축당 4096 이하임. 색상/opacity/anchor/pivot은 0..1이고 비유한 값은 거부함.

계층은 최대 32 parent 단계, Grid는 1..64 열, gap은 0..2048, container padding은 0..1024, Flex weight는 .001..1000임. Rich run은 요소당 128개, 합친 run Text는 16,384 UTF-8 bytes, FontFile은 4,096 UTF-8 bytes 이하임. history의 과거/미래 이력 합계는 최대 128개이며 active edit baseline을 포함한 snapshot 추정 저장량을 32 MiB 이내로 제한하고 오래된 이력을 먼저 제거함. 단일 content snapshot이 32 MiB를 넘으면 편집은 `InsufficientResource`로 거부됨. 이는 allocator/GPU/작업 중 복사본을 포함하는 전체 프로세스 메모리 한도가 아님.

자동 배치의 Fixed는 지정 크기, Fill은 남은 공간을 Flex 비율로 분배한 크기, Hug는 자식/실제 native text 측정 크기임. 최종 크기는 Min/Max로 제한하며 텍스트 padding 뒤에 최소 1 pixel을 남김. 공간이 부족하면 고정 크기와 최소 크기를 줄이지 않고 overflow함. Row/Column은 줄바꿈 없이 배치하며 Grid는 균등한 열/행 track을 사용함. Stretch는 cross-axis의 지정 크기도 덮어쓸 수 있음. 형제의 Order로 flow 순서를 바꾸며 같은 Order는 생성 순서임. Order/Z는 각각 ±1,000,000 이하이며 Order는 Z/keyboard 순서를 바꾸지 않음. Flow 자식의 X/Y·anchor는 배치에 사용하지 않고 pivot·rotation·scale은 최종 slot에 적용함. `Layout.Absolute=true`는 flow에서 빠져 부모 content의 anchor/X/Y를 사용함. Hug 크기는 변환 전 자식 bounds를 기준으로 하며 같은 축의 Hug 부모→Fill 자식 및 Hug 부모에 대한 absolute anchor는 순환 의존으로 거부함. 숨긴 자식은 flow 공간을 차지하지 않음.

부모 transform·Visible·Enabled와 ancestor clip이 자식에 적용됨. Z는 형제 안에서만 비교하고 각 subtree를 한 stacking 단위로 그림. 스타일/opacity를 부모에서 자동 상속하지 않음. Clip/Scroll은 부모의 padding 안쪽 **사각형**을 local 좌표에서 clip하며 `UiElement::Clip`은 viewport 축에 정렬된 추가 clip임. Content extent와 scroll 한도는 변환 전 자식 layout bounds를 사용함. SetScroll 입력은 축당 0..2,000,000이고 실제 offset은 layout의 overflow에 clamp됨. Undo/Redo/Cancel/Load는 입력 capture·활성화 큐·런타임 scroll을 초기화함. 너무 작거나 큰 합성 transform은 resolve 오류로 진단함.

리치텍스트는 markup parser 없이 구조화된 UTF-8 run으로 작성함. optional 필드가 없으면 요소의 typography를, Color가 없으면 현재 버튼 상태의 Text 색을 상속함. Family와 FontFile은 각각 상속하므로 다른 파일의 첫 family를 사용하려면 Family를 빈 문자열로 override함. 줄바꿈·정렬·padding은 paragraph 전체에 적용하고, 행 간격은 base와 run의 최대 font size × LineHeight로 통일함. OS shaping은 이어 붙인 텍스트 전체에 적용되며 glyph fallback은 native engine을 따름.

```cpp
lv::UiCanvas ui;
lv::UiElement column;
column.Kind = lv::UiKind::Panel;
column.Container.Flow = lv::UiFlow::Column;
column.Container.Padding.fill(16);
column.Layout = {24, 24, 360, 200};
auto parent = ui.Add(column); // 각 Result의 성공을 확인한 뒤 Value() 사용
lv::UiElement label;
label.Parent = parent.Value();
label.Layout.WidthSizing = lv::UiSizing::Fill;
label.Layout.HeightSizing = lv::UiSizing::Hug;
lv::UiTextRun emphasis;
emphasis.Text = "Minvex ";
emphasis.Weight = 700;
emphasis.Color = lv::UiColor{.6f, .4f, 1, 1};
lv::UiTextRun body;
body.Text = "rich text";
label.Runs = {emphasis, body};
auto added = ui.Add(label);
// BeginEdit() → 여러 Set/Add/Remove → CommitEdit() 또는 CancelEdit()
// History().Value().CanUndo/CanRedo를 확인한 뒤 Undo()/Redo() 호출
```

Undo는 삭제/로드 이전의 ID를 복원할 수 있으나, 버린 redo branch의 ID를 새 요소에 재사용하지 않음. 조회한 값 복사본과 Editor 선택 상태는 별도이며 복원 뒤 다시 조회함. Hover·focus·입력·font refresh·scroll은 dirty를 만들지 않음. Font 폴더 선택의 Undo는 경로 속성만 복원하고 이미 만든 폴더나 파일을 삭제하지 않음. 성공한 Save는 const 호출이어도 saved marker를 갱신함. 실패한 Save는 dirty와 이력을 유지함.

`InvalidArgument`는 속성/입력 검증, `InvalidHandle`은 제거/로드 후의 ID, `WrongThread`는 소유 스레드 위반, `InsufficientResource`는 요소/큐/할당 한도, `InvalidData`는 UI JSON·font 파일·native raster 실패임. UI IO 오류에는 SourcePath를 제공함. 잘못된 폰트 선택은 렌더링 때도 진단되며 다른 폰트로 조용히 바꾸지 않음. 선택된 폰트에 없는 glyph의 OS fallback은 native text engine을 따름. 시스템 font bytes를 복사/재배포하거나 사용자 font를 OS 전역에 설치하지 않음.

Standalone은 absolute `ViewerInputEvent::X/Y`, 키 입력, `Character` 이벤트를 UI에 먼저 전달함. UI가 소비한 입력은 OnInput/기본 카메라에 전달하지 않음. 이미 시작된 카메라 드래그는 UI가 소비한 버튼 해제에서도 종료함. Embedded Host는 `GetUi().ProcessInput()`에 **viewport 내부 logical 좌표와 logical 크기**를 전달하고 소비 결과에 따라 자체 입력을 차단함. `EmbeddedFrameOptions::UiScale`은 framebuffer/logical 비율이며 기본 1임. UI를 사용하면 Host viewport도 축당 4096 이하로 제한됨.

Editor의 **UI Designer**에서 계층·container/sizing·run별 서식·style·font를 편집하고 별도의 UI Undo/Redo를 제공함. Drag/typing의 연속 속성 변경은 하나의 편집으로 묶고 Escape로 취소할 수 있음. UI Designer에 focus가 있고 text input이 자체 편집 키를 사용하지 않을 때 Ctrl+Z·Ctrl+Y/Ctrl+Shift+Z·Ctrl+S를 UI에 전달하며 Scene 이력은 별도임. New UI·Load UI·Quit은 미저장 UI의 Save/Discard/Cancel을 제공함. Scene의 New/Open은 독립 UI를 유지함. UI는 Save UI로 따로 저장함.

**UI Designer → + Number**는 `UiKind::NumberInput`을 추가합니다. Placeholder는 필드가 비었을 때 표시됩니다. 초기값·최솟값·최댓값·단위는 **Apply number settings**로 함께 검사하고 반영합니다. Preview에서 클릭 후 입력한 값은 런타임 상태이며 UI 문서와 Scene을 수정하지 않습니다. `Esc`는 필드 포커스를 해제하고 입력값을 유지합니다.

Font/raster 실패는 UI 미리보기 오류로 표시하고 Scene 표시를 유지함. 속성을 고치거나 Retry preview로 다시 시도함. `minvex_ui_overlay`는 Column/Hug·rich run·묶음 theme 변경과 Undo/Redo 예제임. UI v2는 v1만 지원하는 이전 reader로 읽을 수 없음. 폰트 선택과 글자 raster 결과는 운영체제의 텍스트 엔진을 따름.

## 좌표·변환 계약

- 오른손 좌표계, Y-up, 카메라 로컬 전방 -Z임.
- 행렬은 column-major 저장·column vector 곱이며 `projection * view * model * position` 순서임. `Transform::Matrix()`는 `T * R * S`이고 원근 나눗셈 후 깊이 범위는 [0,1]임.
- 삼각형 목록과 CCW 앞면을 사용함. `MeshData`는 32-bit index, `Vertex`는 Position·Normal·Color·TexCoord·Joint/Weight 4개·Tangent를 포함함. 정확한 배열 타입은 [Mesh.h](../include/minvex/Mesh.h)를 따름.
- 비유한 값·singular Transform·잘못된 Quaternion은 공개 검증 함수의 계약에 따라 거부함. `DecomposeTRS()`는 shear를 TRS로 가장하지 않고 거부함. 모델 Import의 단위·좌표 변환과 오류는 Asset 진단을 확인함.

## Asset 로딩과 Scene 구성

| 기능 | 접근법과 역할 |
|---|---|
| 모델 읽기 | `AssetRegistry::LoadModel(path, settings)`로 glTF/GLB·OBJ/MTL·FBX를 읽고 immutable `ModelHandle`을 얻음. `ImportSettings`로 좌표·단위·자원 한도를 설정함. `InspectModel/ValidateModel`로 내용과 오류를 조회하고 `ImporterRegistry`로 importer를 등록함 |
| 캐시·재임포트 | `PrepareModel/AddPrepared`로 준비와 게시를 분리함. `ReimportModel/ReplacePrepared`는 Asset ID를 유지하며 후보를 교체함. `Scene::ReplaceModel`로 해당 Asset을 공유하는 인스턴스에 반영함 |
| 비동기 로딩 | `AssetLoader::Submit` → `Poll` → Ready 모델을 owner thread에서 게시함. `Cancel/Forget`으로 작업과 보관 결과를 정리함. Viewer는 `AddModelAsync/GetAssetLoad/CommitModelLoad/CancelModelLoad`를 제공함 |
| Hot Reload | `AssetHotReload::Watch/Synchronize/Poll`로 의존 파일 변경을 조회함. Viewer는 `SetHotReload(true)`와 `PollHotReload(now)`를 제공함. 실패 원인은 `GetAssetLoadError()`로 확인함 |
| 객체 계층 | `Scene::CreateObject/AddModel`, `SetParent`, `SetTransform/SetWorldTransform`, `SetVisible`, `RemoveObject`로 구성함. `GetObject/ObjectIds/GetWorldTransform/GetModelBounds`로 조회함. `RemoveObject`는 subtree를 함께 제거함 |
| 재질·변형 | `GetMaterial/SetMaterial/ResetMaterial`은 인스턴스 재질 override를 관리함. `GetAnimation`의 Player로 Pose·Morph·재생 상태를 제어함. 원본 Asset은 변경하지 않음 |
| 프로젝트 저장 | `SaveScene/LoadScene`은 Scene과 외부 모델 참조를 저장·복원함. `CopyModelToProject`는 모델 및 의존 자산을 프로젝트로 복사함. `SavePose/LoadPose`는 Skeleton에 대응하는 Pose를 저장·복원함 |

CPU에서 직접 Scene을 사용할 때는 `UpdateAnimations(deltaSeconds)`로 시간을 진행합니다. Viewer에서는 기본 실행 루프가 진행합니다. Scene에서 받은 참조는 객체 삭제·모델 교체·문서 편집 뒤 다시 조회하세요.

`Scene`과 `AssetHotReload`를 사용하는 C++ 프로젝트에서는 같은 빌드의 SDK 헤더와 라이브러리를 함께 적용하고, 해당 타입을 사용하는 모든 모듈을 다시 빌드하세요.

`Scene::CollectRenderItems()`가 돌려주는 `RenderItem::Pose`는 읽기 전용 스냅샷입니다. 같은 모델·클립·재생 시점의 단순 재생이나 기준 자세는 한 번의 수집 안에서 같은 스냅샷을 참조할 수 있습니다. 객체 식별에는 `RenderItem::Object`를 사용하세요. 인스턴스마다 플레이어, 이벤트 큐, 모프 가중치와 월드 변환은 독립적으로 유지됩니다. 블렌딩·관절 오버라이드·IK·하이힐 보정은 각각의 설정을 반영합니다.

`AssetLoader` 한 개가 보관하는 요청은 완료·취소 상태를 포함해 최대 64개(`AssetLoader::MaxRetainedJobs`)입니다. 한도를 넘으면 `Submit`은 `InsufficientResource`를 반환합니다. 결과를 사용한 뒤 `Forget`을 호출해 자리를 비우세요. 실행 중인 요청은 먼저 `Cancel`해야 합니다.

`AssetHotReload::Synchronize`는 입력 목록의 Asset ID별로 원본, 읽은 의존 파일과 누락 파일을 감시합니다. 새 경로는 등록 시점의 상태를 기준으로 삼고, 같은 ID에 남아 있는 경로는 아직 조회하지 않은 변경을 유지합니다. `Poll(now)`은 초 단위의 단조 증가 시간으로 호출합니다. 1초에 한 번까지 파일 크기와 최종 수정 시각을 검사하며, 여러 파일이 바뀌어도 ID마다 한 번만 반환합니다. 크기와 수정 시각이 모두 같은 변경은 직접 재임포트하세요.

가져오기 요청을 나눠 처리하려면 `PollBatch(now, limit)`에 이번에 받을 수 있는 ID 수를 전달하세요. 한도가 0이어도 파일 변경을 기록합니다. 남은 ID는 다음 파일 검사 전에 다시 호출해도 받을 수 있고 같은 ID의 연속 변경은 전달 전까지 하나로 합칩니다. `Synchronize`에서 빠진 ID의 대기 항목은 제거됩니다. Viewer와 Editor는 로딩 작업에 빈자리가 생기면 대기한 변경을 가져옵니다.

### 기본 인체 모델

`<minvex/Human.h>`의 `MakeHumanModel()`은 `minvex::assets`에 내장된 자료로 `HumanPreset::Male` 또는 `HumanPreset::Female` 메시와 51개 변형 본을 생성합니다. 반환된 `ModelHandle`은 불변이며 기본 프리셋의 핸들은 여러 인스턴스에서 공유할 수 있습니다. `ModelAsset::Human`에서 `Requested` 입력값과 자동값을 해석한 `Measurements`를 조회할 수 있습니다. 모델은 발바닥을 Y=0에 두고 +Z를 향하는 미터 단위 T자 기준 자세를 사용합니다. 로컬 애니메이션 팩이 있으면 모델에 클립이 추가됩니다. [Human.h](../include/minvex/Human.h) · [원본 모델 및 라이선스](../NOTICE)

```cpp
#include <minvex/Human.h>
#include <minvex/Scene.h>

lv::Scene scene;
lv::HumanMeasurements body;
body.HeightCm = 178.f;
body.WeightKg = 73.f;
body.WaistCm = 82.f;
const auto person = scene.AddModel(lv::MakeHumanModel(lv::HumanPreset::Female, body));
body.ArmLengthCm = 60.f;
scene.SetHumanMeasurements(person, body);
```

치수는 cm, 몸무게는 kg입니다. 0을 설정하면 프리셋, 키, 몸무게에서 자동으로 계산합니다. 몸무게는 자동 둘레와 연부 조직의 볼륨을 바꾸는 시각적 입력입니다. 다리 길이는 발바닥에서 고관절 중심까지, 몸통 길이는 고관절에서 목 밑 관절까지의 높이입니다. 팔 길이는 T자 자세에서 어깨 관절과 손목 사이의 수평 거리이며, 어깨너비는 양쪽 어깨 관절 사이 거리입니다. 둘레는 기준 자세에서 가슴·허리·엉덩이 또는 팔다리의 지정 단면을 기준으로 조정합니다. Scene 객체의 `Transform`은 모델 치수에 추가로 적용됩니다.

키는 135–215cm, 몸무게는 35–155kg입니다. 다리와 몸통 길이를 함께 지정하면 머리와 목에 키의 12.5–22.5%가 남아야 합니다. 음수, 비유한 값, 모델의 관절 비율이나 단면 범위를 벗어난 조합은 `std::invalid_argument`로 거부합니다. Scene 편집은 해당 Scene의 호출자 스레드에서 실행합니다. 체형 교체 시 개별 재질, 소켓, 기준 자세에 대한 수동 본 변형을 보존하며 새 기준 자세와 호환되지 않는 공유 스켈레톤 바인딩은 교체 전에 거부합니다. 길이가 다른 모델에 저장된 Pose를 재사용하려면 대상 리그에 맞춰 리타기팅해야 합니다.

Editor의 **Hierarchy → + Human**에서 모델을 추가한 뒤 **Inspector → Body measurements → Apply measurements**로 적용합니다. 장면 v21부터 프리셋과 입력 치수를 포함하며 열 때 메시와 리그를 복원합니다. 현재 SDK는 장면 v1부터 v31까지 읽을 수 있습니다.

### 인체 애니메이션 팩

Mixamo 원본 FBX는 사용자가 로컬에 준비합니다. `MINVEX_HUMAN_ANIMATION_DIR`에 팩 디렉터리를 지정한 뒤 `minvex_human_motion`을 실행하세요. [Adobe Mixamo 라이선스 안내](https://community.adobe.com/questions-696/mixamo-faq-licensing-royalties-ownership-eula-and-tos-589400)

- `LoadHumanAnimationPack(directory)`은 폴더의 Mixamo 호환 FBX를 파일명 순으로 읽어 불변 팩을 반환합니다. 파일 하나를 클립 하나로 읽고 확장자를 뺀 이름을 클립 이름으로 사용합니다. 여러 테이크가 있는 Mixamo 파일에서는 `mixamo.com` 테이크를 읽습니다. 팩은 최대 32개 파일, 파일당 32 MiB 및 120초, 전체 100만 본 샘플을 지원합니다. 팩을 읽은 뒤에는 데이터를 메모리에서 공유합니다.
- `WithHumanAnimations(model, pack)`은 클립이 없는 Minvex 및 호환 Mixamo 스킨 리그에 팩을 적용한 불변 모델 핸들을 반환합니다. 재생 상태는 각 인스턴스의 `AnimationPlayer`에서 설정합니다. 리타기팅은 30Hz로 샘플링한 본 회전과 체형 비율을 반영한 골반 이동을 사용합니다. 손가락은 양쪽 리그에 해당 본이 있을 때 적용합니다.
- 기본 팩은 처음 호환 인체를 만들거나 가져올 때 `MINVEX_HUMAN_ANIMATION_DIR`에서 찾습니다. 소스에서 빌드할 때 `MINVEX_LOCAL_HUMAN_ANIMATION_DIR` CMake 경로 또는 `assets/human-animations`도 사용할 수 있습니다. 모델 자체의 클립이 우선하며 `ImportSettings::ImportAnimations=false`는 가져온 모델의 자동 적용을 끕니다. 팩이 없으면 인체가 기준 자세로 열리고, 잘못된 팩 또는 샘플 예산 초과는 모델 경고로 확인할 수 있습니다. 명시적으로 팩을 로드하면 파일 접근 오류와 가져오기 오류를 호출자가 처리합니다.
- 클립을 선택한 Scene을 다시 열려면 같은 이름과 순서의 클립을 공급하는 팩을 로드해야 합니다. Scene은 재생 설정을 저장하고 FBX 동작 파일은 로컬 팩에서 읽습니다. Quick Start의 `minvex_human_motion --save example.mvxscene.json`으로 현재 예제 구성을 저장할 수 있습니다. [HumanAnimation.h](../include/minvex/HumanAnimation.h)

### 의상 제작 및 피팅

`MakeGarmentModel(body, spec)`은 미터 단위의 불변 의상 메시를 생성합니다. `minvex::assets`는 기본 인체와 호환되는 외부 인체의 실제 메시 단면과 관절을 사용합니다. 기본 패턴은 크루넥·슬림핏 티셔츠, 드레스 셔츠, 후디, 와이드진, 운동용 반바지, 플리츠 스커트, 스니커즈, 하이힐, 야구 모자, 안경, 헤드폰과 가방입니다. 장면에 넣을 때는 `minvex::scene`의 `WearGarment`로 인체 자식 객체를 만들고 `SetGarment`로 같은 객체의 치수를 갱신합니다. [Garment.h](../include/minvex/Garment.h) · [Scene.h](../include/minvex/Scene.h)

같은 패턴의 치수를 다시 맞추면 현재 천의 충돌 환경과 중력·바람 설정을 이어받습니다. 고정점의 정점 목록이 같으면 앱에서 지정한 월드 좌표 목표도 이어받습니다. 새 형상에서 천의 움직임은 다시 계산합니다.

가져온 인체는 발바닥이 Y=0 근처이며 +Y가 위, +Z가 앞, +X가 왼쪽인 미터 단위 T포즈로 내보냅니다. 변환을 베이크한 단일 스킨, 단일 메시와 삼각형 프리미티브를 사용합니다. 입력 범위는 키 1.15–2.45m, 삼각형 50,000개 이내입니다. 스킨에는 `Pelvis`, `Belly`, `Chest`, `Neck`, `Head`와 양쪽의 `UpperArm`, `Forearm`, `Palm`, `Hip`, `Shin`, `Foot`, `Toes`에 각각 `.L` 또는 `.R` 접미사를 붙인 관절이 필요합니다. 충돌에는 몸 바깥을 향하는 면과 닫힌 피부 표면이 필요합니다. `CanFitGarments`로 가져온 자산의 구조를 검사하고 `MakeGarmentModel`은 기준 자세도 검증합니다. `Scene::SetModel`로 호환 인체를 교체하면 착장된 의상을 함께 다시 맞춥니다. Editor의 **Body measurements**는 생성 인체를 편집합니다. 가져온 인체는 원본에서 체형을 수정한 뒤 다시 가져오거나 다른 인체 모델로 교체합니다.

```cpp
#include <minvex/Garment.h>
#include <minvex/Scene.h>

lv::Scene scene;
const auto body = scene.AddModel(lv::MakeHumanModel(lv::HumanPreset::Female));
lv::GarmentSpec shirt;
shirt.Style = lv::GarmentStyle::FittedTee;
shirt.Fit.Size = 0.5f; // M과 L 사이
const auto worn = scene.WearGarment(body, shirt);
shirt.Fit.LengthPercent = 105;
scene.SetGarment(worn, shirt);
scene.UpdateCloth(1.0 / 60.0);
```

`Size`의 -1, 0, 1, 2, 3은 S, M, L, XL, XXL에 대응하며 중간값을 허용합니다. 사이즈에 따른 변화량은 패턴별로 다릅니다. 상의는 어깨와 몸판·소매, 하의는 허리·힙과 바짓단을 구분해 조절합니다. 동봉한 패턴의 변화량은 예시용 추정치이며 제조사 실측표와 차이가 날 수 있습니다. `WidthPercent`와 `LengthPercent`는 75–135 범위입니다. 신발의 `ShoeLengthMm`는 230–290mm를 받습니다. **Fit to body**(`FollowBody=true`)는 입력한 체형에 맞춰 패턴을 다시 계산합니다. **Fixed pattern**(`FollowBody=false`)은 내장 의상에서 착용자와 같은 기본 인체 프리셋의 치수를 사용하고, 외부 의상에서 `ReferenceBody` 기준의 소스 패턴을 사용합니다. 상품별로 제작한 메시를 비교하려면 외부 의상과 고정 패턴을 함께 사용합니다. `Size=0`, `WidthPercent=100`, `LengthPercent=100`을 쓰면 추가 그레이딩 없이 배치합니다. 외부 신발은 고정 패턴에서도 `ShoeLengthMm`에 따라 길이 축이 맞춰집니다.

현재 소스의 `GarmentFit::FollowPose`는 천 시뮬레이션의 스키닝 가이드와 자세별 늘어남·굽힘 기준을 제어합니다. 상품 패턴을 유지하면서 가이드를 사용하려면 `FollowBody=false`, `FollowPose=true`로 설정합니다. `FollowPose=false`는 가이드를 끄며 고정점·충돌은 계속 적용됩니다. 값을 비워 두면 `FollowBody`를 따릅니다. Scene v24는 명시한 값을 기록하고 이전 레시피는 이 기본 동작을 따릅니다. [Garment.h](../include/minvex/Garment.h)

`GarmentFit::Fabric`은 원단의 피팅 방식입니다. 기본값 `lv::GarmentFabric::Standard`는 패턴의 여유와 퍼짐을 유지합니다. `lv::GarmentFabric::BodyHugging`은 착용자의 표면을 기준으로 여유를 줄이고 늘어남과 굽힘을 제한합니다. 스커트는 허리부터 밑단까지 높이별로 두 다리를 함께 감싸는 외곽선을 따릅니다. 밀착 스커트의 패턴 폭은 착용자 단면으로 정해지므로 `WidthPercent`와 `Size`의 폭 배율은 적용되지 않습니다. `LengthPercent`와 `Size`의 길이 배율은 유지됩니다. 움직임과 충돌 보정에 필요한 간격이 남으며 원본의 색상·텍스처는 유지됩니다. 원단 의상에서 `FollowBody=true`로 사용합니다. 고정 패턴이나 신발·액세서리에 밀착 원단을 지정하면 `MakeGarmentModel`이 `std::invalid_argument`를 던집니다.

```cpp
lv::GarmentSpec skirt{};
skirt.Style = lv::GarmentStyle::PleatedSkirt;
skirt.Source = assets.LoadModel(skirtPath);
skirt.Fit.Fabric = lv::GarmentFabric::BodyHugging;
auto fitted = lv::MakeGarmentModel(body, skirt);
```

밀착 설정을 사용한 장면은 Scene v30으로 저장합니다. 설정이 없는 이전 장면은 `Standard`로 읽습니다. 설치 SDK의 CMake 변수 `Minvex_GARMENT_FABRIC_SCENE_VERSION`에서 해당 버전을 확인할 수 있습니다.

`model->Garment->FitReport`에서 요청값(`Requested`), 기준 인체(`PatternReference`), 체형 맞춤 여부(`BodyAdapted`)와 자세 적용 전 메시 경계(`RestBoundsMeters`)를 읽습니다. 신발은 그레이딩 직후의 길이(`ShoeLengthAfterGradingMm`), 발 여유를 적용한 패턴 길이(`AppliedShoeLengthMm`), 발 여유로 길이를 늘렸는지(`ShoeLengthIncreasedForClearance`)를 제공하며 `FittedShoeLengthMm`도 패턴 길이를 계속 반환합니다. 밑창 등 디테일을 포함한 메시 전체 치수는 경계에서 읽습니다.

원단은 고정점과 본을 따라 움직입니다. 천 솔버는 상·하의의 인체 캡슐 충돌 뒤 자세를 적용한 인체 삼각형 표면을 사용해 움직이는 천 정점의 근거리 관통을 보정합니다. 내장 와이드진·반바지는 각 바짓가랑이를 해당 다리에 바인딩하고, 가랑이 주변의 긴 변은 중점에서도 인체 접촉을 샘플링합니다. 카탈로그 상의는 착용자의 가슴 단면에 맞춰 옆선의 여유를 조절하고, 몸판에 가까운 흉곽의 스키닝 가중치를 반영합니다. 플리츠 치마는 골반에서 양쪽 허벅지로 가중치를 분산하고, 앉을 때 두 다리를 함께 감싸는 충돌면을 사용합니다. 자세 가이드를 사용하는 원단은 자세에 맞춘 늘어남과 굽힘 기준을 사용합니다. 신발과 액세서리는 부위별 본 자세를 따릅니다. `scene.InspectGarmentContact(worn)`은 화면과 독립적으로 LOD0 정점, 변의 중점, 면 중심을 샘플링합니다. 보고서는 검사 수, 최대 깊이, 허용오차를 넘은 지점의 의상 삼각형 번호와 월드 좌표를 담습니다. 기본 허용오차는 1mm이며 깊이는 현재 인체 표면의 가장 가까운 점까지의 거리입니다. 샘플 사이에 생기는 교차는 놓칠 수 있습니다. `GetGarmentColliders()`는 본을 따라 움직이는 SDK 충돌 캡슐의 월드 좌표를 반환합니다. [천 시뮬레이션](#천-시뮬레이션)

`InspectGarmentLayerContact(first, second)`는 같은 착용자의 서로 다른 두 의상에서 자세 또는 천 물리를 적용한 LOD0 삼각형을 검사합니다. 길이가 0.1mm를 넘는 비공면 교차 구간만 세고, `CrossingCount` 전체 개수와 시각화용 월드 좌표 구간을 최대 256개 반환합니다. 겹쳐 있는 면과 점 접촉은 집계 대상에서 제외됩니다. 잘못된 의상 조합은 `std::invalid_argument`로 보고합니다.

의상 스타일과 함께 `Source`를 지정하면 해당 스타일의 치수와 바인딩을 원본 에셋에 적용합니다. 카탈로그 원본은 +Y 위쪽, +Z 앞쪽입니다. 후디·셔츠·티셔츠와 운동용 반바지는 T포즈 기준 패턴에 맞춰 제작했습니다. 몸통과 소매, 골반과 바짓단은 각각 봉제선을 공유합니다. 목둘레·커프스·허리 고정점에서 멀어질수록 천이 자세를 따라갈 때 허용되는 변위가 커집니다. 상의는 면 원단, 운동용 반바지는 나일론 원단의 직조 질감과 광택을 사용합니다. `GarmentSourceFilename(style)`은 원본 파일 이름을, `FindGarmentSourceDirectory(executable)`는 실행 파일과 작업 디렉터리 근처의 에셋 폴더를 반환합니다. 원본 파일과 UV·텍스처를 보존합니다. 착장 메시에서는 일부 GLB의 막힌 허리·목·밑단을 열고, 한 짝으로 제공된 신발은 반대쪽에 대칭으로 배치합니다. 원단의 `GarmentData::SimulationMesh`는 물리용 정점과 렌더링 정점의 연결을 소유합니다. 이때 `Pins`는 물리 메시 정점 번호이며 `GetClothSurface`와 두 접촉 검사 API는 표시되는 LOD0 메시를 사용합니다.

외부 의상 GLB를 사용할 때는 **Add garment → Fit imported asset → Pattern**에서 형태가 가까운 패턴을 고르고 가져온 에셋을 선택합니다. C++에서는 같은 패턴을 `GarmentSpec::Style`로 지정하고 `Source`에 원본 모델 핸들을 전달합니다. 한 재질의 정적 삼각형 프리미티브 하나를 사용하며 +Y가 위, +Z가 앞입니다. 소매를 내린 상의와 하의는 원본의 중심과 높이를 정규화하고 단면에서 몸판·소매·가랑이 위치를 추정합니다. 파일 이름을 바꿔도 같은 피팅을 적용합니다. 기본 제공 맨투맨·폴로·조거·데님 쇼츠에는 원본 GLB의 `ModelAsset::ContentHash`로 해당 품목의 그레이딩을 선택합니다. 다시 내보내 내용이 달라진 파일이나 새로 가져온 파일은 지정된 스타일의 일반 패턴을 사용합니다.

가져온 의상은 원본 재질의 양면 표시 설정을 따릅니다. 깊게 굽힌 팔꿈치에는 옷감 삼각형의 모서리와 중앙을 검사하고, 인접한 봉제면까지 확인해 관통을 보정합니다. 몸을 앞으로 숙여 앉으면 치마 허리단은 골반의 착용 위치를 따르고 아래 패널은 다리의 자세에 맞춰 변형됩니다. 미리보기에서도 상의 밑단과 하의의 변형된 렌더링 표면 사이에 간격을 확보하도록 보정합니다.

glTF/GLB의 정적 `EXT_texture_webp` 텍스처는 내장 이미지, 데이터 URI 또는 로컬 파일에서 읽습니다. 디코딩한 RGBA 픽셀에는 `ImportSettings`의 이미지 크기와 메모리 한도가 적용됩니다.

glTF/GLB의 `KHR_texture_transform`과 `TEXCOORD_1` 이상의 UV 세트는 가져올 때 정점 UV에 반영합니다. 정점마다 UV가 하나이므로 한 재질의 텍스처는 같은 UV 세트와 변환을 써야 합니다. 기본색·노멀·금속성/거칠기 맵이 서로 다르면 `UnsupportedFeature`로 거부하고, 발광·오클루전 맵만 다르면 해당 맵을 빼고 경고를 남깁니다. `KHR_mesh_quantization`의 정수 위치·노멀·탄젠트·UV·모프 변화량은 float로 변환합니다. Draco와 Meshopt 압축은 지원하지 않습니다.

노멀이 없는 glTF·OBJ에서 면적이 0인 삼각형은 방향을 계산할 수 없으므로 노멀을 +Z로 채웁니다.

FBX는 모든 속성이 같은 꼭짓점을 하나의 정점으로 공유합니다. 모프 타깃이 있는 메시는 저장된 장면과의 호환을 위해 삼각형 꼭짓점마다 정점을 유지합니다. `MaxVertices`는 공유하기 전의 개수에 적용합니다.

`GarmentCatalog()`는 기본 제공 GLB 23종의 이름, 파일명, 피팅 패턴과 권장 원단 설정을 반환합니다. 목록의 수명은 프로그램 실행 기간과 같습니다. `FindGarmentSourceDirectory() / entry.Filename`에서 원본을 읽고 `spec.Style = entry.Style`을 지정합니다. 같은 패턴을 공유하는 의상도 권장 설정이 다를 수 있습니다.

새 의상을 체형에 맞출 때는 `spec.Fit.Fabric = entry.DefaultFabric`으로 카탈로그의 권장 설정을 적용할 수 있습니다. 데님 미니스커트는 `BodyHugging`, 나머지는 `Standard`입니다. 직접 만든 `GarmentSpec`의 기본값은 `Standard`이며 저장된 장면은 기존 원단 설정을 유지합니다. Editor에서는 **Garment fitting → Pattern fit → Fit to body**를 선택한 뒤 **Fabric fit**에서 **Standard** 또는 **Body-hugging**을 고르고 **Apply fitting**을 누릅니다.

기본 남성 체형에서 `baggy-wide-leg-jeans.glb`의 M 사이즈는 기본 폭 100%일 때 힙 여유량이 약 18cm입니다. 피팅 스튜디오 예제는 이 청바지에 `spec.Fit.WidthPercent = 91`을 적용해 약 8cm로 시작합니다.

| 외부 메시 | 패턴 | 착용 시 적용되는 동작 |
|---|---|---|
| 반소매 폴로 셔츠 | `CrewNeckTee` | 몸판과 짧은 소매를 분리해 어깨와 위팔에 맞춤 |
| 긴소매 스웨트셔츠 | `Hoodie` | 팔꿈치에서 위팔과 아래팔의 움직임을 혼합 |
| 반바지 | `GymShorts` | 체형 피팅 시 좌우 허벅지의 폭과 앞뒤 두께를 높이별로 재고 각 바짓단을 해당 다리에 연결 |
| 긴 바지·조거 | `WideLegJeans` | 밑단을 막는 얕은 면을 열고 양쪽 다리에 각각 연결. 체형 피팅 시 종아리 폭을 기준으로 와이드진은 일자로 내리고 조거는 발목 쪽으로 좁힘 |
| 미니·맥시 스커트 | `PleatedSkirt` | 원본 비율로 길이와 퍼짐을 추정. 체형 피팅 시 일반 원단은 힙에서 밑단까지 자연스럽게 펼치고 밀착 원단은 두 다리를 감싸는 외곽선을 따름 |
| 반소매 원피스 | `Dress` | 허리에서 몸판과 치마를 이어 두고, 연속된 치마가 두 다리 바깥을 감싸도록 피팅 |
| 후드 달린 긴 망토 | `HoodedCloak` | 목둘레 위의 후드는 머리를 따라가고, 망토 자락은 별도 소매 없이 어깨 아래로 늘어짐 |
| 한 짝의 운동화·워크부츠 | `Sneaker` | 신발 길이에 비례해 높이를 정하고 발목 위에서 발과 정강이의 움직임을 혼합 |

원피스와 후드 망토에는 `Standard` 원단을 사용합니다. 두 패턴은 원본의 단면에서 허리 또는 후드와 자락의 경계를 추정합니다. 형상이 크게 다른 원본은 가져올 때 적합성 오류가 발생하거나 별도 정렬이 필요할 수 있습니다. 신발과 닿는 바지는 높은 신발 목의 옆면을 따라 이동할 수 있습니다. 빠른 동작에서 남은 교차는 접촉 검사로 확인할 수 있습니다.

체형 맞춤 상의는 어깨 경사와 위팔 아래쪽, 갈비뼈 단면을 따라 재단합니다. 슬림핏·크루넥 티셔츠와 드레스 셔츠의 앞면은 배 표면을 따라 여유를 줄입니다. 원본 메시를 천으로 시뮬레이션하고 자세 추종을 켜면 어깨와 배는 기준 자세에서 찾은 피부 삼각형을 계속 추적합니다. 폭과 사이즈를 키우면 이 보정이 약해집니다. 후디는 배 부분과 시보리에 루즈핏 여유를 둡니다.

목둘레 위로 솟은 카라가 확인되면 안쪽과 바깥쪽을 같은 국소 좌표계에서 재단해 원본의 접힘과 층 간격을 유지합니다. `GarmentRenderAttachment::SkinFollow`는 카라처럼 형태를 유지하는 부분에서 스키닝의 반영 비율을 나타냅니다. `0`이면 천 프록시를 따르며, `1`이면 스키닝된 위치에서 시작해 접촉 보정을 적용합니다. 이 값은 피팅할 때 생성됩니다.

보이는 `HighHeel`을 착용하면 `Scene::EvaluatePose`는 수동 자세, 클립, 블렌드 트리 및 플레이어 IK 결과에 신발 접지 보정을 한 번 적용합니다. `GarmentData::Heels`의 왼발과 오른발 순서로 저장된 `PitchRadians`와 `Extents`는 재단된 굽과 앞창으로 계산한 발목 기울기와 발목 기준 신발 경계입니다. `HeelLiftMeters`는 서 있을 때의 기준 상승량입니다. 착석할 때는 골반 상승량을 줄이고 양쪽 다리 IK로 발목 위치를 맞춥니다. 발볼에서 앞발을 펴고, 들어 올린 발에는 원래 동작의 기울기를 점진적으로 적용합니다. `AnimationPlayer::Evaluate`와 캡처한 자세에는 이 착장 보정이 저장되지 않습니다.

접지 보정은 좌우 밑창 아래를 월드 Y 방향으로 각각 탐색합니다. 보이는 지형과 정적 메시가 대상이며, 충돌 그룹을 0으로 설정한 객체는 탐색에서 빠집니다. 탐색 범위는 착용자 기준 바닥 부근에서 신발 길이와 모델 스케일에 비례합니다. 굽과 앞창 아래가 같은 경사면이면 발을 경사에 맞추고, 단차를 걸치면 높은 쪽에 맞춰 신발이 꺾이는 것을 방지합니다. 지면이 검출되지 않은 발에는 착용자 모델의 `Y=0`을 사용합니다. 다리 IK에는 편집 가능한 직접 연결 `Hip → Shin → Foot`과 양의 균일한 허벅지·정강이 로컬 스케일이 필요합니다. 이 조건이 맞지 않으면 기본 발목·발볼 회전과 서기 높이를 사용합니다. Leader Pose를 따르는 인체는 리더의 자세를 사용합니다.

카탈로그 원단의 UV 솔기 양쪽은 위치와 변형을 공유합니다. 플리츠 치마는 같은 높이에서 인체의 바깥쪽 접촉점을 찾아 두 다리를 감쌉니다. 같은 인체가 착용 중인 핸드백의 몸체는 하의 시뮬레이션에 접촉과 마찰을 전달합니다. 핸드백 접촉에는 손 관절을 따르는 상자 근사를 사용합니다.

```cpp
lv::AssetRegistry assets;
const auto catalog = lv::FindGarmentSourceDirectory();
lv::GarmentSpec hoodie;
hoodie.Style = lv::GarmentStyle::Hoodie;
hoodie.Source = assets.LoadModel(catalog / lv::GarmentSourceFilename(hoodie.Style));
scene.WearGarment(body, hoodie);
```

자체 기준 자세와 핀으로 피팅할 때는 `GarmentStyle::Custom`, `Source`, `ReferenceBody`, `Region`을 설정합니다. `Source`는 한 재질을 쓰는 단일 정적 삼각형 프리미티브입니다. **Source alignment** 또는 `OffsetMeters`, `RotationDegrees`, `SourceScale`로 지정한 인체 프리셋의 +Y 위쪽, +Z 앞쪽, 미터 단위 T자 자세에 정렬합니다. UV와 재질을 유지하고 형상과 노멀을 갱신합니다. 천 물리는 원본 정점 번호의 `CustomPins`와 `CustomFabric`으로 조절합니다. 핀 목록이 비어 있으면 위쪽 솔기를 고정합니다. **Show source alignment**는 정렬된 패턴의 미터 단위 치수, 기준 인체, 고정점과 충돌 캡슐을 표시합니다. 부품·프리미티브 개수, 리그와 모프 위반에는 내보내기 단계에서 수정할 항목이 표시됩니다. 천 메시 위상 오류에는 삼각형이나 정점 번호가 표시됩니다. 천의 정점·삼각형·인스턴스 제한은 `Cloth.h`를 따릅니다. 잘못된 입력은 `std::invalid_argument`로 보고합니다.

의상 편집은 장면 소유 스레드에서 실행합니다. 장면 v22는 체형·사이즈·원단과 외부 소스 참조를 저장하며 로드 시 메시와 물리 바인딩을 재생성합니다. 스타일과 원본 소스가 함께 저장된 장면은 이 조합을 지원하는 SDK가 필요합니다. `Source`가 비어 있는 스타일은 내장 패턴으로 생성됩니다. 소스를 사용하는 장면은 파일 및 의존성도 함께 보관합니다. Editor의 **Apply fitting**은 Undo/Redo를 지원합니다.

원피스와 후드 망토가 포함된 장면은 v31로 저장합니다. 설치한 CMake 패키지의 `Minvex_EXTENDED_GARMENT_SCENE_VERSION`에서 버전을 확인할 수 있습니다. `SetModel`과 `SetHumanMeasurements`로 착용자 체형을 교체하면 새 의상 메시의 접촉을 다음 물리 틱 전에 다시 계산합니다.

#### 착장 기준 씬

[WardrobeReference.mvxscene.json](../examples/assets/WardrobeReference.mvxscene.json)은 서 있는 남녀 프리셋에 여섯 착장을 배치합니다. 조거 밑단이 양쪽 발목을 따라 떨어지고, 원피스의 허리와 치맛단이 이어지며, 망토의 후드가 머리를 감싸고 자락은 어깨 아래로 늘어지는 모습을 비교할 수 있습니다. 기준 검사는 고정 자세에서 천을 2초간 갱신한 뒤 같은 착용자의 의상 쌍에 교차가 없고 인체 관통이 원단 3mm, 신발 8mm 아래인지 확인합니다. [씬 생성 코드](../examples/SdkConsumer/WardrobeReference.cpp) · [정면 기준 캡처](../examples/QuickStart/reference/wardrobe-fitting.png)

Windows 소스 빌드의 `minvex_wardrobe_reference --view examples/assets/WardrobeReference.mvxscene.json`은 천이 정착한 상태에서 시작합니다. 하단의 **Walk** 버튼은 제자리 걷기를 재생하고 **Stand** 버튼은 저장한 착용 자세를 복원합니다. **Space**로도 전환할 수 있습니다. 로컬 인체 팩의 **Walking** 클립이 있으면 사용하고, 없으면 예제의 기본 보행 동작을 사용합니다. 데님 미니스커트에는 `GarmentFabric::BodyHugging`을 저장했고 검정 하이힐을 함께 맞췄습니다. Editor에서 같은 파일을 열면 착용자와 피팅을 편집할 수 있습니다.

## 파티클 효과

`minvex::scene`은 CPU 시뮬레이션을 제공함. Cascade의 Effect → Emitter → Module 구조를 따라 효과 하나에 여러 이미터를 묶고, 이미터에서 생성·초기값·가속도·수명별 색과 크기를 정의함. [Epic Games Particle System Reference](https://dev.epicgames.com/documentation/unreal-engine/particle-system-reference?application_version=4.27)

```cpp
#include <minvex/Scene.h>

lv::ParticleEmitter sparks;
sparks.Blend = lv::ParticleBlend::Additive;
sparks.Spawn = {60, 0.5, {{0, 24}}};
sparks.Initial.Lifetime = {0.3f, 0.8f};
sparks.Initial.Velocity = {{-1, 1, -1}, {1, 3, 1}};
sparks.Acceleration = {0, -3, 0};
sparks.ColorOverLife = {{0, {1, 0.7f, 0.2f, 1}}, {1, {1, 0.1f, 0, 0}}};
const auto effect = lv::MakeParticleEffect({sparks});

lv::Scene scene;
const auto object = scene.CreateObject("Sparks");
scene.SetParticleEffect(object, effect, 42);
scene.UpdateParticles(1.0 / 60.0); // 수동 시뮬레이션 예
```

- `MakeParticleEffect()`는 설정을 검증하고 소유하는 불변 핸들을 반환함. 여러 객체나 Scene에서 정의를 공유할 수 있음. `SetParticleEffect()`는 시드가 지정된 독립 재생 상태를 초기화함. 빈 핸들이나 객체 제거는 상태를 해제함. 갱신·조회는 Scene 소유 스레드에서 수행함.
- `Spawn.Delay` 후 생성이 시작됨. `Duration == 0`은 연속 방출이고, 양수는 한 사이클의 초 단위 길이임. `Cycles`는 반복 횟수이며 0은 무한 반복임. 반복 사이클은 최소 1/240초임. 버스트는 사이클마다 지정 시각에 발사되며 종료 시각과 다음 사이클의 시작 시각이 겹치면 둘 다 발생함. `SetParticleEmission(false)`는 생성 시계만 멈추고 살아 있는 입자는 계속 진행함. `RestartParticles()`는 입자·생성 시계·시드를 초기 상태로 되돌리고 생성을 켬.
- 축별 초기값을 시드로 독립 샘플링함. 위치는 초기 위치·속도·일정한 가속도와 실제 경과 시간으로 계산함. 수명 곡선은 정규화된 시각을 선형 보간하고 범위 밖은 가장 가까운 키를 사용함. 색상은 선형 RGBA [0,1], 크기는 월드 단위 전체 너비, `AspectRatio`는 높이/너비임. `ParticleCount()`는 숨은 입자도 포함함. `CollectParticleSprites()`는 전달한 벡터를 월드 공간 스프라이트로 채우며, 트레일은 `TrailEnd`가 있는 세그먼트로 제공함. 결과의 텍스처 포인터는 Scene의 효과 정의를 빌려 쓰므로 효과 교체·제거 전에 소비해야 함.
- World 공간은 한 번의 갱신에서 객체·부모·소켓의 월드 변환을 샘플링해 그 갱신의 새 위치와 속도에 적용함. 가속도는 월드 축을 따름. Local 공간은 위치·속도·가속도를 객체 공간에서 계산하고 스프라이트를 수집할 때 현재 월드 변환을 중심점에 적용함. 부모가 숨겨지면 두 공간의 스프라이트를 숨기며 시뮬레이션은 계속됨.
- 기본 Viewer는 `OnFrame` 이후 파티클을 갱신함. 직접 호출할 때는 `ViewerRunOptions::AdvanceParticles = false`를 사용함. Embedded 앱은 `EmbeddedRenderer::Update()`에서 애니메이션과 파티클을 진행함. `Render()`와 `Scene::UpdateAnimations()`는 파티클 시간을 진행하지 않음.
- 효과당 이미터 16개, Scene당 256개, 이미터당 파티클 용량 16,384, Scene에 장착한 용량 합계 32,768. 이미터당 버스트 32개, 곡선당 키 16개. 용량을 넘는 요청은 가장 최근의 생성 요청부터 유지함. 수명이 끝난 입자는 복구되지 않음. 초당 생성률 0~100,000, 수명 (0,3600]초, 단일 갱신·생성 지속 시간·버스트 시각 0~86,400초, 종횡비 0.01~100을 허용함. 초기 위치·속도·가속도·회전·각속도 성분의 절댓값과 크기·크기 배율은 최대 1,000,000임. 잘못된 값·객체·곡선에는 `std::invalid_argument`, 용량 한도 초과에는 `std::length_error`가 발생함.
- 방출 형상은 초기 위치 범위 위에 Box, Sphere, Disc, Cone을 적용함. Sphere는 구 내부를, Disc와 Cone은 XZ 원판을 샘플링함. Cone의 방출 방향은 +Y를 중심으로 지정한 반각 안에서 샘플링함. 일정 가속도와 선형 항력은 초기값과 경과 시간으로 평가함. 평면 충돌은 시뮬레이션 공간의 Y 좌표에서 Kill 또는 Bounce를 적용함. Bounce는 최대 여덟 번의 접촉을 계산한 뒤 바닥에 정착함.
- Lit·Unlit 뷰의 스프라이트는 불투명 장면 뒤에 깊이 테스트를 사용해 그려짐. PNG sRGB 플립북은 생애 진행률로 왼쪽 위에서 행 우선으로 읽으며 RGB/알파에 수명별 색을 곱함. PNG 8 MiB, 축당 2,048픽셀, 균등 분할 행·열과 생애 반복은 각각 1~64. Scene에는 서로 다른 디코딩 텍스처를 최대 32개 및 합계 64 MiB까지 장착함. 트레일은 최대 10초 길이와 입자당 8개 빌보드 세그먼트, Scene당 추가 세그먼트 32,768개를 지원함. `MaxDrawDistance`의 양수 값은 카메라 거리로 렌더링만 제한함.
- CPU 렌더 경로의 인스턴스 스트림은 RGBA8 색과 플립북 프레임 또는 선분 깊이를 포함해 스프라이트당 32바이트임. Additive 배치를 먼저 제출하고 Alpha는 뷰 공간 깊이의 먼 쪽부터 합성함. 같은 텍스처·격자·렌더러·블렌드로 이어지는 입자를 한 번에 그려 합성 순서를 보존함. [연기와 불꽃 예제](../examples/Particles/Main.cpp)

### 이벤트와 서브 이미터

`EmitEvents`가 설정된 이미터는 Birth, 첫 Collision, 자연 수명 종료 또는 Kill에 따른 Death를 발행합니다. `Scene::PollParticleEvents()`에서 씬 객체 ID, 이미터 인덱스, 생성 순번, 효과 시간과 월드 좌표를 받습니다. 큐는 4,096개이며 넘친 이벤트 수는 반환값의 `Dropped`에 기록합니다. 갱신 단위로 객체와 시간순으로 정렬합니다. `SeekParticles()`는 서브 이미터를 재생하며 공개 큐에 이벤트를 발행하지 않습니다.

`EventRoutes`는 같은 효과의 대상 이미터와 방출 개수를 지정합니다. 새 입자는 이벤트의 월드 좌표에서 생성되고 해당 갱신에서 남은 시간만큼 진행합니다. 이미터당 루트 8개, 대상 대기 버스트 최대 4,096개, 입자 용량은 일반 생성과 공유합니다. 루트가 순환하거나 대상 인덱스가 잘못되면 `MakeParticleEffect()`가 거부합니다.

`Scene::SetParticleEmitterEmission(object, emitter, enabled)`은 대상 이미터의 예정 방출과 이벤트 방출을 함께 제어합니다. 이미터 방출 시계는 꺼져 있는 동안 정지하고 살아 있는 입자의 수명은 계속 진행합니다. `SetParticleEventRoutesEnabled(object, source, kind, enabled)`은 특정 이미터가 발행한 Birth/Collision/Death 중 지정한 종류의 서브 이미터 라우팅을 제어합니다. `PollParticleEvents()`는 발행 이벤트를 계속 반환합니다. 꺼져 있는 동안의 라우팅은 건너뜁니다. 게이트는 효과 인스턴스별로 작동하며 Restart와 Seek를 거쳐 유지됩니다. 효과를 다시 연결하거나 Scene을 열면 기본 상태로 시작합니다. 효과가 없거나 이벤트 종류가 잘못되면 `std::invalid_argument`, 이미터 인덱스 초과는 `std::out_of_range`입니다.

### 충돌과 렌더러

`Collision.Source`는 Plane, Terrain, Mesh, Scene 중 하나입니다. Terrain은 현재 표시되는 지형 삼각형을, Mesh는 표시되는 강체 모델의 LOD0 기본 삼각형을 사용합니다. Scene은 둘 다 사용합니다. 장면 콜라이더는 최대 1,048,576개 삼각형으로 제한되며, 갱신 시점의 형상과 변환으로 점 입자의 이동 구간을 검사합니다. Skin 변형과 Morph 형상은 충돌 계산의 범위 밖입니다.

- **Mesh**는 단위 큐브 또는 라이브러리의 강체 모델을 입자 위치·크기·Y축 회전으로 인스턴싱합니다. 커스텀 모델당 최대 4,096개 삼각형이며 입자의 색과 합성 모드를 사용합니다.
- **Ribbon**은 살아 있는 입자를 생성 순서대로 연결하는 카메라 정면 스트립입니다. **Beam**은 각 입자에서 이미터 공간의 `BeamTarget` 오프셋까지 그립니다. 두 렌더러는 PNG를 사용하면 첫 타일을 선분에 배치합니다.

### GPU 모션과 사용자 모듈 그래프

`ParticleSimulation::Gpu`는 가속도와 항력을 포함한 위치 계산을 네이티브 컴퓨트 패스에서 수행합니다. 결과를 그래픽스 패스에서 GPU 버퍼로 직접 읽습니다. CPU가 생성, 수명, 이벤트, 그래프와 외형을 평가합니다. 충돌·트레일·PNG가 없는 Additive 스프라이트가 GPU 경로를 사용하며, 다른 조합과 WebGL2는 같은 효과의 CPU 경로를 사용합니다. [Epic Games GPU Sprites](https://dev.epicgames.com/documentation/en-us/unreal-engine/gpusprites-type-data?application_version=4.27)

`GetRenderDebugInfo().Value().ParticleEmitters`는 마지막으로 제출한 Lit/Unlit 프레임의 객체 ID·이미터 인덱스, 요청 경로, 실제 제출 경로, GPU 대체 사유와 입자 수를 반환합니다. 프레임에 제출된 입자가 없으면 `Path`는 `None`입니다. 여러 GPU 제약이 있으면 렌더러, 블렌드, 충돌, 트레일, PNG, 컴퓨트 미지원 순서로 첫 대체 사유를 표시합니다. CPU 경로의 `SubmittedParticles`는 CPU 컬링 후 드로우에 제출한 개별 입자 수입니다. 트레일은 해당 입자에 한 번만 포함하며 Ribbon 연결은 세그먼트당 한 입자로 계산합니다. GPU 경로는 셰이더 컬링과 깊이 테스트 전 드로우에 전달된 인스턴스 수를 반환합니다.

`ParticleModuleGraph`는 최대 32개의 스칼라 노드를 연결합니다. Constant, Age, Random, Add, Subtract, Multiply, Min, Max, Sine, Saturate를 지원하며, 출력은 크기·불투명도·회전과 초기 속도입니다. 무작위 입력은 입자 시드에서 계산합니다. 연결은 선언 순서와 무관하고, 잘못된 연결과 순환은 효과 생성 시 거부합니다.

### Editor에서 편집과 재생

**Window → Particles**에서 새 파티클 객체를 만들거나 현재 선택에 효과를 붙입니다. 이미터를 추가·복제·이동·삭제하거나 개별적으로 활성화할 수 있고, 모듈 섹션에서 설정과 수명 곡선의 키를 편집합니다. **Events and sub-emitters**에서 루트를 구성하고 **Event log**에서 미리보기 이벤트를 확인합니다. **Module graph**에서 노드·입력·출력을 연결하고 **Renderer and simulation**에서 형상과 GPU 설정을 선택합니다. 숫자 드래그는 한 단계로 Undo/Redo에 기록됩니다.

**Play scene particles**, **Restart**, **Step**, **Speed**, **Preview time**은 Viewport 미리보기를 제어합니다. `SeekParticles()`는 시드와 현재 객체 변환을 기준으로 선택 효과의 생성을 다시 평가합니다. 재생·일시정지·시간 이동은 씬의 저장 상태에 영향을 주지 않습니다. **Frame emitter**는 씬 카메라를 편집합니다.

Scene v16 이상은 이벤트·루트, 지형·메시 충돌, 렌더러, GPU 설정, 그래프와 v15의 기본 파티클 정보를 저장합니다. 공유 효과와 메시 모델은 한 번만 기록하며 파일 기반 메시와 PNG는 Scene에 대한 상대 경로를 사용합니다. 프로젝트 이동 시 외부 에셋도 함께 이동합니다. 다시 열면 효과 설정을 복원하고 시뮬레이션은 처음부터 시작합니다. reader는 v1~v31이며, 기본 파티클 효과는 v15부터 저장합니다.

### 충돌 그룹과 CPU 계측

`Scene::SetParticleCollisionGroups(id, groups)`로 모델 인스턴스에 32비트 그룹 마스크를 지정합니다. 기본 그룹은 1입니다. `ParticlePlaneCollision::TargetGroups` 기본값은 모든 비트가 켜진 값이며, 지형·메시·Scene 충돌에서 소스 종류와 그룹이 모두 일치하는 표시 모델을 검사합니다. 마스크 0은 검사 대상에서 제외합니다. 객체의 그룹은 자식에게 상속되지 않으며 평면 충돌은 독립적인 높이 설정을 따릅니다. 변경한 그룹은 다음 `UpdateParticles`와 `SeekParticles`에 적용됩니다. 파일에 기본값과 다른 그룹을 저장할 때 Scene v18을 사용합니다. [Particles.h](../include/minvex/Particles.h) · [Scene.h](../include/minvex/Scene.h)

```cpp
constexpr std::uint32_t rainTarget = 1u << 1;
scene.SetParticleCollisionGroups(terrainId, rainTarget);
rain.Collision.Source = lv::ParticleColliderSource::Scene;
rain.Collision.Mode = lv::ParticleCollision::Kill;
rain.Collision.TargetGroups = rainTarget;
scene.SetParticleEffect(rainId, lv::MakeParticleEffect({rain}));
scene.EnableParticleUpdateStatistics(true);
scene.UpdateParticles(1.0 / 60.0);
auto stats = scene.GetParticleUpdateStatistics();
```

계측은 Scene을 갱신하는 스레드에서 켭니다. 마지막 성공한 `UpdateParticles`의 전체 CPU 시간, 충돌 후보 수집·BVH 준비, 충돌 쿼리, 이벤트 게시·라우팅·정렬 시간을 밀리초로 조회합니다. 후보 객체는 소스·그룹·표시 필터를 통과한 모델 인스턴스이며, 후보 삼각형은 BVH에 들어간 강체 삼각형입니다. 세그먼트 쿼리와 실제 삼각형 테스트를 따로 집계합니다. `RebuiltColliders`로 캐시 재사용을 구분합니다. 계측이 꺼졌거나 측정 전이면 조회 결과는 `std::nullopt`입니다. `SeekParticles`와 앱의 이벤트 소비 시간은 별도입니다.

## 카메라·품질·진단

| 기능 | 접근법과 역할 |
|---|---|
| 카메라 | `Scene::MainCamera` 또는 `Viewer::SetCamera()`로 perspective/orthographic 카메라를 설정함. `SetCameraView()`로 표준 시점을 선택하고 `FrameScene()`·`FrameObject()`로 장면이나 조립체를 프레이밍함. 기본 마우스 입력은 Orbit·Pan·Zoom을 처리하며 Host 입력은 `ProcessInput()`으로 전달함 |
| 품질 | `MakeQualityProfile(Low/Medium/High)`와 `Overrides`로 해상도 비율·MSAA·조명·Shadow·FXAA·SSAO·HDR·압축·LOD·FPS·On-Demand를 지정함. `SetQuality()`로 적용하고 `GetQuality()`로 요청값·적용값·조정을 확인함 |
| 지원 기능 | `GetQualityCapabilities()`는 현재 graphics context의 기능과 한도를 반환함. `ExpandQuality()`는 설정을 확장하고 `ResolveQuality()`는 capability와 출력 크기에 맞춰 해석함. `AllowFallback`으로 대체 허용 여부를 정함. `SaveQuality/LoadQuality`로 프로파일을 저장·복원함 |
| 하드웨어·시스템 | `SystemInfo::QueryHardware()`로 창 없이 장치를 열거함. `SystemMonitor::Sample(now)`로 프로세스·시스템 사용량을 조회함. `Metric::Status/Value/Source`를 함께 읽으며 미지원·미수집 값을 0으로 해석하지 않음 |
| 실행 지표 | `Viewer/EmbeddedRenderer::GetTelemetry()`로 현재 장치·Scene 렌더링·자원 비용을 조회함. `FrameMonitor`는 호출자가 제공한 CPU/GPU 시간과 cadence를 집계함. `SaveTelemetry()`는 JSON/CSV를 저장함 |
| 자원·품질 추천 | `EstimateQualityResources()`는 엔진의 논리적 자원 비용을 계산함. `RecommendQuality()`는 capability·메모리·현재 Scene 관측으로 프로파일을 추천함. 논리적 크기는 드라이버 실제 할당량과 다를 수 있음 |
| 렌더링 진단 | `SetDebugView/SetDebugOptions`로 Lit·Unlit·Wireframe·Normal·UV·Depth·Skeleton·BoneWeight·Shadow 진단을 선택함. `DebugDraw`로 선·화살표·상자·구·캡슐·축·Skeleton·카메라 frustum을 작성하고 `SetDebugDraw()`로 복사 전달함 |
| 자원 조회 | `GetRenderDebugInfo()`는 pass·draw·shader·pipeline·texture·buffer 및 최적화 통계를 반환함. native GPU handle의 소유권을 넘기지 않음. `InspectJoint/InspectBoneInfluences`로 본 행렬과 가중치를 조회함 |

### 카메라 시점과 객체 프레이밍

`CameraView`의 `Front`, `Back`, `Left`, `Right`, `Top`, `Bottom`은 각각 +Z, −Z, −X, +X, +Y, −Y 쪽에서 `Camera::Target`을 바라보는 직교 시점입니다. `Perspective`는 위에서 비스듬히 바라보는 원근 시점입니다. 시점을 바꾸면 타깃 위치와 타깃 평면에서의 세로 화면 범위가 유지됩니다. `minvex::scene`의 `MakeCameraView(camera, view)`는 값을 받아 새 `Camera`를 반환하며 잘못된 시점이나 카메라 값에는 `std::invalid_argument`를 던집니다. 독립 호스트나 Embedded 사용자는 반환값을 자신의 `Scene::MainCamera`에 적용할 수 있습니다.

`Viewer::SetCameraView(view)`와 `Viewer::FrameObject(id)`는 Viewer 소유 스레드에서 호출합니다. `FrameObject()`는 가시 상태인 모델과 그 하위 모델을 현재 카메라 방향·투영에 맞춰 프레이밍합니다. 모델이 없는 그룹이나 조립체 루트도 지정할 수 있습니다. 두 호출은 장면 전체의 자동 프레이밍을 끕니다. `FrameScene()`을 호출하면 `ViewerOptions::AutoFrame` 설정이 다시 적용됩니다.

알 수 없는 객체 ID는 `InvalidHandle`, 프레이밍할 가시 모델이 없는 하위 트리는 `InvalidState`, 비유효한 카메라·시점은 `InvalidArgument`, 다른 스레드 호출은 `WrongThread`입니다. 실패 시 현재 카메라가 유지됩니다. 장면 저장은 결과 카메라의 투영·위치·타깃·위쪽 벡터를 기존 Scene 포맷으로 저장합니다. [Scene.h](../include/minvex/Scene.h) · [Viewer.h](../include/minvex/Viewer.h)

### 시네마틱 카메라

`Camera::Cinematic`은 렌즈와 화면 효과 설정입니다. `Camera::Effects`는 현재 카메라의 흔들림과 검은색 페이드 상태입니다. C++에서는 `minvex::scene`의 `<minvex/Scene.h>`로 두 값을 사용하고, 렌더링에는 Standalone `minvex::viewer` 또는 `minvex::embedded`를 사용합니다. Editor의 **Camera → Cinematic**에서 지속 설정을 편집합니다.

| 설정 | 동작과 범위 |
| --- | --- |
| `FocusMode` | `Off`가 기본입니다. `Manual`은 `FocusDistance`로 초점면을 잡습니다. `Auto`는 현재 프레임의 화면 중앙 깊이를 읽고 중앙에 표면이 없으면 주변 네 점을 확인합니다. 후보가 전부 배경이면 `FocusDistance`를 사용합니다. |
| `FocusDistance`, `MaxBlurPixels` | 카메라 전방축 거리 0.001~1,000,000m, 기본 5m입니다. 블러 반경은 720p 기준 0~16px이며 렌더 높이에 비례해 최대 12렌더 픽셀까지 적용됩니다. 기본값은 8이며 0이면 깊이 패스가 생략됩니다. |
| `Aperture` | f/0.7~f/64, 기본 f/4입니다. f값을 낮추면 초점면 밖의 흐림과 플레어 범위·강도가 커집니다. 초점거리는 수직 FOV와 24mm 높이의 가상 센서로 계산합니다. |
| `EV100()`, `ApplyManualExposure` | `log2(Aperture² / ShutterSeconds × 100 / ISO)`를 반환합니다. `Manual`에서 기본으로 EV100 10을 기준으로 노출을 적용합니다. 배율은 2의 `10 - EV100 + ExposureCompensation` 제곱이며 지수는 −16~16으로 제한합니다. 이 배율은 기존 HDR 톤 매핑 전에 적용합니다. |
| `ShutterSeconds`, `ISO`, `ExposureCompensation` | 1/32000~60초, ISO 1~204800, −10~10스톱입니다. 기본 셔터 1/64초, ISO 100, 보정 0은 EV100 10입니다. `Auto`는 밝기와 독립적으로 초점을 조절합니다. |
| `Vignette`, `LetterboxAspect`, `LensFlare`, `FlareThreshold` | 비네트·플레어 강도는 0~1입니다. 레터박스는 목표 가로세로비 1~4에 맞춰 상하를 검게 덮습니다. 출력이 이미 목표보다 넓으면 바가 생략됩니다. 화면 공간 플레어는 노출 적용 전 장면 밝기를 사용하며 임계값은 0~64입니다. 세 효과는 기본 강도·비율 0에서 꺼집니다. |

DOF는 샘플링 가능한 깊이 타깃을 갖춘 네이티브 **Lit 원근 뷰**에서 동작합니다. 불투명·알파 마스크 표면의 깊이로 초점을 정하고, 알파 블렌딩·파티클의 색은 뒤쪽 표면 깊이를 따릅니다. 초점은 즉시 반응합니다. MSAA에서는 각 픽셀의 첫 번째 샘플로 절반 너비·높이의 깊이 텍스처를 만들며, 전체 화면에서 초점 영역을 제외하고 최대 8개 색·깊이 위치를 읽습니다. 색 효과와 노출은 직교 Lit 뷰에서도 적용합니다. UI는 효과 이후에 합성됩니다. WebGL2는 깊이 흐림을 생략하며 C++ SDK가 이 설정의 제어 API를 제공합니다.

`CameraEffects::PlayShake(CameraShake)`는 이전 흔들림을 교체하며 같은 설정과 경과 시간에서 같은 포즈를 만듭니다. `CameraShake`의 범위는 지속 시간 0~60초, 축별 평행 이동 0~100 월드 단위, 회전 0~0.5라디안, 주파수 0.1~120Hz입니다. `StopShake()` 또는 지속 시간 종료 시 기준 포즈로 복귀합니다. 투영·피킹에 흔들린 자세가 필요하면 `Camera::RenderPose()`를 C++ 화면 좌표 함수에 넘깁니다.

`SetFadeOpacity(0..1)`로 검은색 불투명도를 즉시 설정합니다. `FadeIn(seconds)`과 `FadeOut(seconds)`은 현재 불투명도에서 각각 0과 1로 전환합니다. 0초는 즉시 전환입니다. Standalone은 `OnFrame` 전에 `Advance()`를 호출하며 앱이 효과 시계를 관리하려면 `ViewerRunOptions::AdvanceCameraEffects = false`로 설정합니다. Embedded는 Scene 소유 스레드에서 프레임을 넘기기 전에 `Effects.Advance(deltaSeconds)`를 호출합니다. 설정과 상태는 값으로 복사됩니다. 비유한 입력과 범위 밖 값은 `std::invalid_argument`이며 렌더 타깃 예산은 현재 해상도, MSAA 및 활성 효과에 따라 검사합니다.

```cpp
#include <minvex/Scene.h>

void BeginShot(lv::Scene& scene) {
    auto& camera = scene.MainCamera;
    auto& lens = camera.Cinematic;
    lens.FocusMode = lv::DepthOfFieldMode::Manual;
    lens.FocusDistance = 3.0f;
    lens.Aperture = 2.0f;
    lens.ShutterSeconds = 1.0f / 120;
    lens.ISO = 100;
    lens.Vignette = 0.25f;
    lens.LetterboxAspect = 2.39f;
    lens.LensFlare = 0.15f;
    camera.Effects.SetFadeOpacity(1.0f);
    camera.Effects.FadeIn(0.8f);
}

void TrackCenterAndShake(lv::Scene& scene) {
    scene.MainCamera.Cinematic.FocusMode = lv::DepthOfFieldMode::Auto;
    scene.MainCamera.Effects.PlayShake({0.35f, 0.04f, 0.025f, 14.0f, 7});
}

void EndShot(lv::Scene& scene) {
    scene.MainCamera.Effects.FadeOut(0.6f);
}
```

기본값과 다른 렌즈 설정은 Scene v20부터 저장합니다. 장면을 열면 흔들림과 페이드는 초기 상태로 시작합니다. [CinematicCamera.h](../include/minvex/CinematicCamera.h)

```cpp
viewer.SetCameraView(lv::CameraView::Top).Value();
viewer.FrameObject(assemblyId).Value();
```

### Standalone Viewer 경계 상자 피킹

`Viewer::PickObject(float x, float y)`는 좌상단 원점의 논리 창 좌표를 받습니다. `ViewerInputEvent::X/Y`를 그대로 사용할 수 있습니다. 실행 중에는 DPI가 반영된 논리 창 크기를 사용하고, 창 없이 호출하면 `ViewerOptions` 또는 마지막 `Resized` 입력의 크기를 사용합니다. 화면 밖·크기가 0인 viewport·적중 없음은 모두 성공 결과의 `lv::NoObject`로 반환합니다. 비유한 좌표나 유효하지 않은 카메라·경계 상자는 `InvalidArgument`, 소유 스레드 밖에서는 `WrongThread`입니다.

현재 Scene의 원근/직교 카메라와 near/far 구간으로 광선을 계산합니다. 보이는 모델의 포즈·모프가 반영된 경계를 월드 축 정렬 상자로 변환하고, 가장 가까운 교차를 선택합니다. 같은 거리에서는 Scene 순서의 첫 객체를 반환합니다. 마네킹과 옷의 상자가 겹치면 앞선 경계 상자가 선택됩니다. 빈 공간이나 몸 뒤쪽까지 포함할 수 있는 보수적인 상자 판정이며 결과는 `ObjectId`입니다.

UI가 마우스 입력을 먼저 처리합니다. `OnInput`에서 UI를 통과한 왼쪽 버튼 누름을 기록하고, 허용 이동 거리를 넘은 경우 기본 Orbit 컨트롤에 움직임을 넘깁니다. 허용 거리 안에서 놓았을 때 `PickObject(event.X, event.Y)`를 호출하면 클릭으로 선택할 수 있습니다. 피킹 호출 자체는 UI를 검사하지 않으므로 임의 좌표 조회에도 사용할 수 있습니다. `minvex_fitting`은 이 처리 순서와 `Scene::SetModel()`·`SetDebugDraw()`를 한 프로그램에서 보여 줍니다. [피팅 Quick Start](../examples/QuickStart/Fitting.cpp)

### 포인터 캡처와 키 입력

UI를 통과한 `MouseDown`의 `OnInput` 안에서 같은 버튼으로 `CapturePointer(event.Button)`을 호출하면 앱이 포인터를 소유합니다. 캡처 중에는 이동, 휠, 버튼 이벤트가 UI와 기본 카메라를 건너뛰고 `OnInput`에 도달합니다. 다른 버튼을 놓아도 캡처를 유지합니다. 같은 버튼을 놓거나 `FocusLost`가 오면 앱이 종료 이벤트를 받고 `GetPointerCapture()`는 `None`을 반환합니다. `ReleasePointer()`로 일찍 반환할 수 있으며 키보드 입력은 기존 UI 처리 순서를 따릅니다. 주 버튼이 눌릴 때 캡처하지 못한 경우 일반 UI·앱·카메라 우선순위가 적용됩니다.

`KeyDown/KeyUp`은 방향키, A–Z, 상단 숫자키 및 Home/End, Page Up/Page Down, Insert를 `ViewerKey`로 전달합니다. `Repeat`로 반복 누름을 확인하고 문자열 입력에는 Unicode `Character`를 사용합니다. 이전 `ViewerKey` 열거 상수 값은 유지됩니다. Viewer 입력 API는 소유 스레드에 한정되며 UI가 먼저 소비한 일반 입력은 `OnInput`에 전달되지 않습니다. [적재 Quick Start](../examples/QuickStart/LoadPlanning.cpp)

### 화면 좌표 변환과 표면 피킹

`Viewer::WorldToScreen/ScreenToWorld/ScreenRay`는 모두 좌상단 원점의 **논리 창 픽셀**을 사용합니다. `WorldToScreen`은 투영 깊이를 반환하며, `ScreenToWorld`의 깊이는 near=0, far=1입니다. Ray 원점은 원근 카메라의 눈 위치 또는 직교 카메라 평면의 화면 좌표에 대응하는 위치입니다. Ray 방향은 단위 벡터이며 `MinDistance/MaxDistance`는 카메라 clip 거리까지의 월드 단위입니다. 화면 변환은 화면 밖 좌표도 지원합니다. 빈 viewport, 비유한 값, 원근 카메라 뒤에서의 투영은 `InvalidArgument`입니다. `minvex::scene`에서도 `Camera`와 `ViewportSize`를 직접 넘기는 동일 이름의 함수로 변환할 수 있습니다.

`Scene::PickSurface(ray, object)` 및 `Viewer::PickSurface(x, y, object)`는 보이는 모델의 LOD0 삼각형을 양면에서 검사합니다. 객체 필터를 지정하면 해당 인스턴스와 조상 경로의 가시성·변환·포즈 의존성만 평가합니다. 적중 결과에는 `Object`, `Position`, Ray 원점 기준 `Distance`, `Part`, `Primitive`, `Triangle`, `Barycentric`이 포함됩니다. 포즈·스키닝·모프와 Scene 계층 변환을 반영합니다. CPU 삼각형 검사이며 재질의 알파 마스크와 현재 GPU LOD는 검사 범위에 포함되지 않습니다. 미적중·삭제된 ID·숨김·화면 밖은 빈 `std::optional`입니다. `PickObject()`는 경계 상자 선택을 제공합니다. [Scene.h](../include/minvex/Scene.h) · [Viewer.h](../include/minvex/Viewer.h)

정적 메시를 처음 선택할 때 Scene이 원본 삼각형 순서에 따라 경계 상자 색인을 만들 수 있습니다. 같은 모델의 여러 인스턴스가 이 색인을 공유합니다. Scene당 경계 상자 데이터는 최대 16 MiB, 색인은 최대 1,024개이며 모델의 수명을 연장하지 않습니다. 모델 데이터는 게시한 뒤 불변으로 유지하고, 형상을 바꿀 때는 새 핸들을 `SetModel`이나 `ReplaceModel`로 연결하세요. 스키닝·모프·천 표면은 현재 정점을 직접 검사합니다. 같은 거리에 여러 삼각형이 적중하면 객체 생성 순서, 부품, 프리미티브, 원본 삼각형 순서로 먼저 나온 적중을 선택합니다.

### 조립·검사 모듈

`minvex_inspection_viewer SharedBox.glb`에서 부품을 클릭하고 **Isolate part**로 격리합니다. **Section plane → Enable**로 절단면을 켜고 **Measure**로 두 점을 선택합니다. **Save view**와 **Restore view**는 `<모델>.mvxinspection.json`을 사용합니다. `--view <경로>`로 위치를 지정할 수 있습니다.

`find_package(Minvex CONFIG REQUIRED COMPONENTS inspection)`으로 선택형 C++ 모듈을 가져오고 `minvex::inspection`을 연결합니다. `AssemblyInspection`은 기존 `Scene`과 유효한 모델 객체에 연결되며, Standalone과 Embedded는 같은 Scene 상태를 렌더링합니다. 호출자가 Scene의 수명을 관리하고, 검사 모듈은 불변 모델 핸들을 공유합니다. Scene 소유 스레드에서 호출합니다. 모델 교체나 객체 제거 뒤에는 새 검사 인스턴스를 연결합니다. [Inspection.h](../include/minvex/Inspection.h) · [독립 검사 앱 예제](../examples/QuickStart/Inspection.cpp)

- `PartCount()`와 `PartName(index)`는 가져온 모델의 `ModelAsset::Parts`를 따릅니다. GLB에서는 렌더링 가능한 메시 노드 하나가 부품입니다. 같은 메시를 참조하는 노드도 개별 부품으로 선택할 수 있습니다. `Isolate(index)`는 해당 객체의 부품 하나를 표시하고 `Isolate(std::nullopt)`는 전체를 복원합니다.
- `SetSection(SectionPlane{normal, offset})`은 장면에 월드 좌표 절단 평면 하나를 설정합니다. 정규화한 법선에 대해 `dot(normal, position) >= offset`인 쪽의 메시와 그림자를 남깁니다. `offset` 단위는 월드 단위입니다. `SetSection(std::nullopt)`로 해제합니다. 단면은 열린 표면으로 표시합니다.
- `Pick(ray)`와 `Measure(ray)`는 연결된 객체의 보이는 LOD0 삼각형을 검사합니다. 격리한 부품과 절단 평면을 적용합니다. 측정은 클릭 시점의 월드 좌표를 저장하며 `Distance()`는 두 점의 3D 직선 거리를 반환합니다. GLB의 기본 단위는 미터입니다. 세 번째 적중부터 새 측정을 시작하고, 빗나간 광선은 기존 점을 유지합니다.
- `Capture()`와 `Restore(view)`는 메모리에서 검사 상태를 복원합니다. `Save(path)`와 `Load(path)`는 최대 16 KiB의 `MinvexInspection` v1 JSON을 사용합니다. 카메라 시점·투영, 격리 인덱스, 절단 평면, 최대 두 측정점을 저장합니다. 원본 파일 이름이 달라도 가져온 에셋의 내용과 버전, 인스턴스 월드 변환이 같으면 복원할 수 있습니다. 파일 형식이나 모델·변환이 다르면 현재 검사 상태를 유지하고 오류를 반환합니다.

```cpp
#include <minvex/Inspection.h>

lv::AssemblyInspection inspection(scene, objectId);
inspection.Isolate(0);
inspection.SetSection(lv::SectionPlane{{0, 1, 0}, 0.15f});
if (auto saved = inspection.Save("assembly.mvxinspection.json"); !saved) {
    // Report saved.Error() to the host application.
}
```

### 3D 부품 조립 간섭 검사

`InspectAssemblyInterference(scene, pairs, options)`는 지정한 쌍의 정적 LOD0 표면을 CPU에서 검사합니다. GPU 없이 `minvex::inspection`에 연결하고 Scene 소유 스레드에서 호출합니다. `AssemblyPartRef`는 Scene 객체 ID와 `ModelAsset::Parts` 인덱스입니다. 같은 메시를 공유하는 노드도 인덱스가 다르면 별개 부품입니다. GLB 노드와 Scene 부모·소켓 변환을 포함한 장착 위치를 사용합니다. 가시성, 부품 격리, 절단 평면과 렌더링 LOD는 판정에 영향을 주지 않습니다.

```cpp
#include <minvex/Inspection.h>

const std::array pairs{lv::AssemblyPartPair{{gearbox, housingPart}, {sensor, 0}}};
const auto report = lv::InspectAssemblyInterference(scene, pairs);
if (report) {
    for (const auto& pair : report.Value()) {
        // Use pair.Parts and the world-space pair.Crossings in the host UI.
    }
} else {
    // Show report.Error() as an incomplete inspection.
}
```

- **판정**은 비공면인 두 삼각형의 내부가 공통 교선에 겹치는 길이를 사용합니다. `MinimumCrossingMeters` 기본값은 `0.0001`m이고, 이 값을 초과하는 교차를 반환합니다. 점·변 접촉과 공면 중첩은 교차 수에서 제외합니다. 표면이 완전히 포함되는 경우, 여유 간격, 관통 깊이와 이동 경로는 별도 검사가 필요합니다. 강체의 정적 배치를 사용하고 활성 포즈, 스키닝·모프·천 변형은 `UnsupportedFeature`로 처리합니다.
- **결과**에는 교차가 있는 쌍만 들어갑니다. 중복·역순 입력을 합쳐 부품 참조 순으로 반환합니다. 쌍마다 최대 8개 월드 좌표 선분을 반환하며, 추가 선분을 검출했으면 `MoreCrossings`를 설정합니다. 호출자가 결과를 소유합니다. Scene을 수정하거나 다시 열면 새 객체 ID와 배치로 다시 검사하세요.
- **한도와 오류**는 요청 최대 32,768쌍, 서로 다른 부품에서 읽은 입력 삼각형 최대 250,000개, 기본 삼각형 후보 쌍 검사 1,000,000회입니다. `MaxTrianglePairTests`로 후보 검사 예산을 조절합니다. 한도 초과는 `InsufficientResource`입니다. 존재하지 않는 부품이나 같은 부품끼리의 쌍은 `InvalidArgument`로 구분합니다. 성공한 빈 결과는 검사할 교차가 0쌍임을 뜻하고, 실패는 `Result`의 오류 값을 반환합니다.
- **뷰어**는 `--inspect`에서 적용된 옵션과 기본 모델의 부품, 활성 옵션끼리 검사합니다. `--part sensor clear`로 정상부터 시작한 뒤 교차 옵션을 적용하고 **Focus crossing**과 **Section**으로 위치를 확인합니다. 정적 비교 씬의 왼쪽은 정상, 오른쪽은 센서가 하우징과 교차한 구성입니다. [기어박스 카탈로그](../examples/assets/GearboxInterference.mvxcatalog.json) · [비교 씬](../examples/assets/GearboxInterference.mvxscene.json) · [뷰어 소스](../examples/QuickStart/Product.cpp)

### 제품 옵션과 호환성

`minvex_product_viewer AccessoryStand.mvxcatalog.json`에서 **Finish**와 슬롯별 **Part**를 고른 뒤 **Apply selection**으로 적용합니다. **Save selection**은 기본적으로 `<카탈로그>.mvxproduct.json`에 저장합니다. `--selection <경로>`로 위치를 선택하고 `--restore`로 시작 시 복원합니다.

`find_package(Minvex CONFIG REQUIRED COMPONENTS product_configurator)`로 설치 SDK의 선택형 모듈을 가져오고 `minvex::product_configurator`를 연결합니다. `ProductConfigurator`는 기존 Scene의 제품 객체와 `AssetRegistry`에 연결됩니다. 호출자가 Scene과 레지스트리의 수명을 관리하고, 각 호출은 Scene 소유 스레드에서 실행합니다. 모듈이 만든 슬롯과 부착 객체는 Scene의 소유입니다. 다른 제품 모델로 바꾸면 새 구성기를 연결합니다. [ProductConfigurator.h](../include/minvex/ProductConfigurator.h) · [독립 실행 예제](../examples/QuickStart/Product.cpp)

- **카탈로그**는 `MinvexProductCatalog` v1 JSON이며 최대 128 KiB입니다. `model`과 부품 경로는 카탈로그 파일 기준으로 해석합니다. 제품 ID, 기본 모델, 재질 인덱스 하나, 최대 마감 32개와 슬롯 8개, 슬롯별 옵션 16개를 지원합니다. 슬롯은 이름이 고유한 모델 노드를 기준으로 하며, 부착 프레임과 부품 상대 변환은 각각 `position`, XYZW `rotation`, `scale`로 구성합니다. [전시대 카탈로그](../examples/assets/AccessoryStand.mvxcatalog.json)
- **마감**은 재질의 선형 RGB·금속성·거칠기를 바꿉니다. 기존 베이스 텍스처와 알파를 유지합니다. `original`은 구성기를 연결할 때의 재질 상태를 복원합니다.
- **선택과 적용**은 마감 ID와 슬롯별 부품 ID로 구성합니다. 부품을 지정하지 않은 슬롯은 비어 있습니다. `Check()`는 카탈로그의 슬롯과 허용 마감을 검사합니다. 허용 마감 목록을 생략하거나 빈 배열을 지정하면 모든 마감을 허용합니다. `Apply()`는 호환되는 조합의 부품을 처음 사용할 때 읽고 기존 소켓 경로로 붙입니다. 카탈로그 충돌이나 에셋 준비 실패가 발생하면 현재 표시 중인 조합을 유지합니다. 이전에 장착한 옵션은 Scene에 숨은 상태로 남아 선택 시 재사용됩니다.
- **저장과 복원**은 최대 16 KiB의 `MinvexProductSelection` v1 JSON을 사용합니다. 카탈로그 ID, 기본 모델의 내용 식별자, 마감 ID, 슬롯별 부품 ID를 저장합니다. `Load()`는 같은 카탈로그와 기본 모델인지 확인한 뒤 현재 카탈로그의 호환 규칙을 적용합니다.

### 모델 버전 비교

`minvex_comparison_viewer MaintenanceGearbox.glb MaintenanceGearboxAlt.glb`에서 **Before / After**로 같은 시점을 비교합니다. 추가는 초록, 삭제는 빨강, 이동은 주황, 메시·재질 변경은 보라색 경계로 표시됩니다. **Isolate part**로 선택한 부품을 확인하고 `F`로 두 모델을 함께 화면에 맞춥니다.

`find_package(Minvex CONFIG REQUIRED COMPONENTS model_comparison)`으로 CPU 비교 모듈을 가져오고 `minvex::model_comparison`을 연결합니다. `CompareModelVersions(before, after, options)`에 가져온 두 `ModelAsset`을 전달합니다. 입력을 읽는 동안 호출자가 두 에셋의 수명과 불변성을 유지합니다. 장면이나 GPU 컨텍스트가 필요하지 않습니다. [ModelComparison.h](../include/minvex/ModelComparison.h) · [독립 비교 앱](../examples/QuickStart/Comparison.cpp)

- **부품 대응**은 버전 간 고유한 노드 계층 경로를 우선합니다. 남은 부품은 고유한 노드 이름으로 대응하며, 이름 없는 노드는 고유한 메시 이름을 사용할 수 있습니다. 남은 후보가 중복되거나 대응에 쓸 이름이 없으면 **Unresolved**로 표시합니다.
- **변경 판정**은 추가·삭제·이동·메시·재질을 반환합니다. 이동은 임포트 좌표의 위치, 회전 또는 스케일 차이를 포함합니다. 위치 허용 오차 기본값은 축당 `0.0001` 모델 단위이며 선형 행렬은 각 성분에 `0.00001 × max(1, |a|, |b|)`를 적용합니다. 모델의 원점과 축이 같은 상태에서 비교합니다.
- **메시·재질**은 LOD0의 정점·인덱스·모프 데이터, 재질 값과 텍스처 픽셀·샘플러를 비교합니다. 테이블을 재배열해도 부품의 이름과 참조하는 데이터 값을 기준으로 비교합니다. 메시의 정점 순서·삼각형 순서 변경은 메시 데이터 변경으로 표시합니다. 애니메이션 클립과 런타임 변형은 별도 비교 대상입니다.
- **결과 행**은 변경 후 부품 순서와 변경 전 전용 부품 순서로 반환됩니다. 각 행은 양쪽 부품 인덱스, 메시 경계, 배치 변환과 조합 가능한 변경 플래그를 가집니다. 미확정 행에는 현재 확인할 수 있는 한쪽 부품의 정보가 들어갑니다.

### 차량 주행 시뮬레이션

[차량 뷰어](../examples/QuickStart/VehicleDemo.cpp)는 기본으로 쿠페를 엽니다. `--bike`를 붙이면 모터사이클을 표시합니다. [추가 예제 빌드](#설치-sdk의-추가-예제)에서 목적에 맞는 타깃을 선택하세요.

| 실행 명령 | 동작 |
|---|---|
| `minvex_vehicle_preview [--bike]` | MuJoCo 없이 차체와 바퀴가 움직이는 기구학 예제입니다. [표시 코드](../examples/QuickStart/VehicleScene.h) |
| `minvex_vehicle_demo [model.xml] [--bike]` | MuJoCo로 접촉과 주행을 계산합니다. XML을 생략하면 차종에 맞는 동봉 모델을 사용합니다. [차량과 로봇 예제 빌드](#mujoco-예제-빌드) |

정차 중 제품 시점에서 마우스로 회전·확대할 수 있습니다. 기구학 미리보기는 후륜 축의 이동 경로와 각 바퀴의 회전 반경으로 조향과 구름을 계산합니다. 동봉 물리 모델에는 현가장치 시험용 요철이 있습니다. 물리 화면 오른쪽에는 바퀴별 현가장치 변위(mm), 노면 하중(N), 미끄럼 속도(m/s)가 표시됩니다. 다른 경로의 XML은 [지원하는 MJCF 기본 도형](../examples/QuickStart/PhysicsGeometry.h)을 모델 위치에 그립니다.

`W`·`S`로 전진·후진, `A`·`D`로 좌우 조향합니다. 방향키로도 조작할 수 있습니다. `Space`는 제동, `R`은 초기화입니다. 전진이나 후진을 시작하면 추적 시점으로 바뀝니다. `C`로 제품 시점과 추적 시점을 전환합니다. 물리 예제의 `G`는 노면 마찰 계수 0.95·0.10, `L`은 미끄럼 보조를 전환합니다. 자동차는 `T`로 후륜·사륜 구동을, 모터사이클은 `B`로 균형 보조를 바꿉니다.

`--frames N`은 지정한 프레임 수만큼 뷰어를 실행합니다. `--exercise`는 세 프레임에 걸쳐 입력을 재현합니다. 1초 가속 후 속도가 0.5 m/s를 넘고 1.25초 제동 후 속력은 제동 직전의 30% 미만이어야 합니다. 시점 전환과 초기화, 물리 예제에서는 마찰·구동 또는 균형·미끄럼 보조 전환도 확인합니다.

차량 모듈은 MuJoCo 4.1.0을 사용하는 선택형 CPU 컴포넌트입니다. `MINVEX_BUILD_VEHICLES=ON`으로 구성하고 `MINVEX_MUJOCO_ROOT`를 지정합니다. 설치한 SDK에서는 같은 MuJoCo 경로를 준 뒤 `find_package(Minvex CONFIG REQUIRED COMPONENTS vehicle)`와 `minvex::vehicle`을 사용합니다. Windows에서는 `mujoco.dll`이 실행 파일과 함께 필요하며, 예제 빌드는 DLL을 복사합니다. Apple Silicon의 설치 경로는 `mujoco.framework`의 상위 디렉터리입니다. [MuJoCo SDK 설치 안내](https://mujoco.readthedocs.io/en/4.1.0/programming/index.html)

**모델과 좌표계**는 [VehicleSimulation.h](../include/minvex/VehicleSimulation.h)와 두 MJCF 예제를 함께 참고하세요. `lv::VehicleSimulation::Load(path, layout)`에 `lv::VehicleLayout::Car` 또는 `Motorcycle`을 지정합니다. 차체 `chassis`의 전방은 +X, 왼쪽은 −Z이고 월드 위쪽은 +Y입니다. 주 노면은 `road`, 선택형 요철은 `bump`입니다.

- [자동차](../examples/assets/VehicleCar.xml)의 바퀴 접두사는 `front_left`, `front_right`, `rear_left`, `rear_right`이고 [모터사이클](../examples/assets/VehicleMotorcycle.xml)은 `front`, `rear`입니다. 각 접두사에 `_tire` 지오메트리, `_suspension`·`_spin` 관절, `_motor` 토크 입력을 연결합니다. 앞바퀴에는 `_steer` 위치 입력도 필요합니다.
- 제어기는 예제의 구동 기어비와 입력 범위를 사용합니다. 질량·관성, 스프링 강성, 댐핑과 스트로크 한도는 MJCF에서 정합니다. 예제는 강체 타이어의 접촉에 노면 마찰 계수가 적용되도록 노면 우선순위를 높였습니다. [MuJoCo 접촉 마찰](https://mujoco.readthedocs.io/en/4.1.0/computation/index.html#contact)

**입력과 제어**는 `SetControls(lv::VehicleControls)`로 지정하며 다음 틱부터 새 입력을 줄 때까지 유지됩니다. 범위를 벗어난 값과 비유한 값은 `InvalidArgument`로 거부하고 이전 입력을 유지합니다.

| 입력·설정 | 범위와 동작 |
|---|---|
| `Throttle` | −1은 후진, +1은 전진입니다. 진행 반대 방향으로 입력하면 `ForwardSpeed`의 절댓값이 0.12 m/s를 초과하는 동안 모든 바퀴를 제동하고, 그 이하가 되면 요청한 방향으로 구동합니다. |
| `Brake` | 0~1입니다. 양수이면 구동 토크를 차단하고 모든 바퀴의 회전 반대 방향으로 제동합니다. |
| `Steering` | −1은 우측, +1은 좌측 조향입니다. 후진 시에도 같은 쪽으로 앞바퀴가 향하고 차체 회전 방향은 반대가 됩니다. 조향 명령은 초당 최대 4만큼 변하며, 저속에서 중립부터 최대까지 0.25초가 걸립니다. 중심 조향각 한도는 자동차 ±0.45 rad, 모터사이클 ±0.38 rad이며 고속에서 줄어듭니다. 자동차는 애커먼 방식으로 안팎 바퀴의 목표각을 달리합니다. |
| `SetDrive()` | 기본 `VehicleDrive::RearWheel`은 후륜 구동입니다. 자동차의 `AllWheel`은 네 바퀴에 구동 토크를 나눕니다. 모터사이클에 지정하면 `UnsupportedFeature`를 반환합니다. |
| `SetRoadGrip()` | `road`와 `bump`의 미끄럼 마찰 계수입니다. 단위 없이 0~3이며 기본값은 0.95입니다. |
| `SetTractionAssist(bool)` | 기본값은 `true`입니다. 바퀴 둘레의 속도와 선회 시 좌우 속도 차를 반영한 차축 속도를 비교해 구동 중 헛돌거나 제동 중 잠기는 바퀴의 토크를 줄입니다. |
| `SetBalanceAssist(bool)` | 모터사이클에서 기본값은 `true`입니다. 차체 기울기와 회전 속도에 따라 균형을 잡는 토크를 가합니다. |

**측정**은 `Step(ticks)` 성공 후 같은 틱에서 비교하세요. 한 번에 최대 10,000틱을 진행하며 `World().TimeStep()`은 틱당 초를 반환합니다. 예제의 1틱은 2 ms입니다. `Step(0)`은 시간·조향·누적 거리를 진행하지 않고 현재 상태를 갱신합니다. `Chassis()`는 월드 자세와 속도를 반환하고, 읽기 전용 `World()`에서 지오메트리 자세를 조회할 수 있습니다.

| 조회 | 값과 단위 |
|---|---|
| `Telemetry()` → `lv::VehicleTelemetry` | `ForwardSpeed`·`LateralSpeed`는 차체 기준 전방·좌측 속도(m/s)입니다. 후진은 음수입니다. `YawRate`는 월드 +Y축 회전 속도(rad/s)로, 좌회전이 양수입니다. |
| `Distance` | 초기화 이후 월드 XZ 평면의 이동 거리(m)를 틱마다 누적합니다. 후진도 양의 거리로 더합니다. |
| `GroundedWheels`·`NormalLoad` | 현재 `RoadLoad`가 양수인 바퀴 수와 모든 바퀴의 `RoadLoad` 합계(N)입니다. |
| `Steering`·`ChangingDirection` | 애커먼 보정 전 적용한 중심 조향각을 최대각으로 나눈 값과 반대 방향 입력에 따라 제동 중인지 여부입니다. |
| `Wheels()` → `std::vector<lv::VehicleWheelState>` | `SuspensionTravel`은 기준 위치에서 위쪽으로 이동한 거리(m), `SpinRate`는 회전 속도(rad/s), `MotorTorque`는 제동을 포함한 실제 토크(N·m)입니다. |
| 바퀴별 `NormalLoad`·`RoadLoad` | 각각 모든 접촉의 수직항력 합계(N), 그중 `road`·`bump`에서 받은 하중(N)입니다. |
| 바퀴별 `SlipSpeed` | 정지한 노면에 대해 접촉점의 접선 속력(m/s)을 접촉 하중으로 가중 평균합니다. 미접지 상태이거나 타이어를 포함한 MJCF 바디에 이름이 없으면 0입니다. |

한 인스턴스는 한 번에 한 스레드에서 사용합니다. `Reset()`은 배치·시간·조작·누적 거리를 초기화하고 구동 모드, 노면 마찰과 두 보조 설정은 유지합니다.

### 로봇팔 작업 셀 시뮬레이션

`minvex_robot_workcell RobotWorkcell.xml`에서 **Blocked travel**과 **Free travel**은 목표각이 같을 때 장애물에 따라 관절각·모터 토크·접촉력이 어떻게 달라지는지 보여 줍니다. **Fold arm**으로 로봇 자체 접촉을 확인하고, **Open gripper**로 두 손가락을 구동합니다. [빌드 명령](#mujoco-예제-빌드)

`RobotSimulation`은 MuJoCo 4.1.0의 강체 동역학과 접촉 제약을 사용하는 CPU 모듈입니다. 소스 빌드에서 `MINVEX_BUILD_ROBOTICS=ON`을 켜고 공식 SDK 경로를 `MINVEX_MUJOCO_ROOT`에 지정합니다. 같은 옵션으로 설치한 Minvex의 소비자는 `MINVEX_MUJOCO_ROOT`를 지정한 뒤 `find_package(Minvex CONFIG REQUIRED COMPONENTS robotics)`와 `minvex::robotics`를 사용합니다. Windows에서 사용자 실행 파일에는 MuJoCo의 `mujoco.dll`이 필요합니다. 소스와 설치 Quick Start는 Viewer 옆으로 DLL을 복사합니다. Apple Silicon에서는 공식 배포본의 `mujoco.framework`가 포함된 디렉터리 또는 MuJoCo의 헤더·동적 라이브러리 설치 폴더를 지정합니다. [MuJoCo 네이티브 SDK 안내](https://mujoco.readthedocs.io/en/4.1.0/programming/)

- **모델**은 MuJoCo가 해석하는 MJCF 또는 URDF 파일입니다. 액추에이터, 충돌 프록시, 질량·관성, 마찰 및 관절 한계는 모델에서 정의합니다. 작업 셀 예제는 네 개의 회전 관절, 두 개의 직선 관절, 힘 한도가 있는 위치 액추에이터와 예측 접촉을 사용합니다. 예제의 질량과 구동 파라미터는 시연용입니다. [작업 셀 MJCF](../examples/assets/RobotWorkcell.xml) · [MuJoCo 접촉 계산](https://mujoco.readthedocs.io/en/4.1.0/computation/index.html#speculative-contacts)
- **시뮬레이션**은 인스턴스가 모델과 상태를 소유합니다. 한 인스턴스는 한 번에 한 스레드에서 사용합니다. `SetControl(name, value, input)`은 모델의 액추에이터 입력 하나를 설정합니다. 선언된 입력 범위를 벗어난 값과 유한하지 않은 값은 오류를 반환합니다. `Step(ticks)`는 모델의 고정 간격으로 최대 10,000틱을 진행합니다. 0틱은 위치·접촉 스냅샷을 갱신합니다. `SetMocapPosition()`으로 고정 지그 등 모션 캡처 바디 위치를 지정하고 `Reset()`으로 초기 시각과 상태를 복원합니다.
- **결과**는 `Joint()`에서 회전 관절의 라디안·rad/s·N·m 또는 직선 관절의 미터·m/s·N을 반환합니다. `GeometryPoses()`와 `Contacts()`는 위치를 Minvex의 +Y 위쪽 좌표와 미터로 변환해 소유된 스냅샷을 반환합니다. `Contacts()`에는 두 지오메트리 인덱스, 접점·법선, 부호 있는 분리 거리와 법선력이 들어 있습니다. `Geometries()`의 메타데이터는 시뮬레이터 수명 동안 빌려 쓰며 뷰어는 평면·구·캡슐·원기둥·상자를 그립니다. [공개 헤더](../include/minvex/RobotSimulation.h)
- **오류**는 모델 읽기 실패, 알 수 없는 모델 이름, 명령 범위와 수치 오류를 `Result`로 표현합니다. 적분 중 수치 오류가 발생하면 `Reset()` 후 새 동작을 시작합니다. Win x64 소스와 설치 SDK 검증 기준이며 Apple Silicon 실행은 검증 대상입니다.

### 로봇·설비 상태 재생

`minvex_robot_replay RobotArm.mvxreplay.json`에서 **Play / Pause**, 시간축, 초 단위 입력과 이벤트 이동으로 재생 시점을 설정합니다. 대상이 있는 이벤트를 선택하면 카메라가 해당 모델로 이동합니다. `--model arm.glb`로 관절 이름이 일치하는 GLB를 연결할 수 있습니다.

`minvex::robot_replay`와 `<minvex/RobotReplay.h>`를 사용합니다. `LoadRobotRecording(path)`는 최대 16 MiB의 `MinvexRobotReplay` v1 JSON을 읽습니다. 관절 채널은 Scene 사용자 키와 모델의 고유한 노드 이름, 기준 로컬 회전축을 지정합니다. 최대 관절 128개, 센서 64개, 샘플 100,000개, 이벤트 4,096개를 지원합니다. 샘플 시간은 0초부터 엄격히 증가하고, 배열은 채널 순서를 따릅니다. [샘플 기록](../examples/assets/RobotArm.mvxreplay.json)

`RobotReplay(scene, recording)`은 Scene 객체에 연결하고 0초를 적용합니다. `Seek(seconds)`는 기록 범위 내로 클램프하고 연속된 각도 샘플을 선형 보간합니다. 각도는 연속적인 도 단위이며, 센서 값은 다음 샘플까지 마지막 값을 유지합니다. `ActiveEvent()`는 현재 시점까지 도달한 마지막 이벤트 인덱스를, `SeekEvent(index)`는 이동한 이벤트의 대상 객체를 반환합니다. 대상이 없는 이벤트는 `NoObject`를 반환합니다. 호출자는 Scene 수명과 실행 루프를 소유하고 Scene 소유 스레드에서 호출합니다. 대상 모델을 교체하면 새 재생기를 연결합니다.

### 의상 피팅 검수

**두 착장을 나란히 비교하려면** [피팅 스튜디오](../examples/QuickStart/Fitting.cpp) `minvex_fitting`을 엽니다. 왼쪽 A는 기준 착장이고 B가 편집 대상입니다.

1. 성별과 체형을 고릅니다. 가슴둘레 80~115, 허리둘레 60~110, 힙 둘레 80~125, 어깨폭 30~46을 cm로 입력하고 **체형 적용**을 누릅니다. 빈칸은 프리셋 기본값을 씁니다. 체형 비율도 인체 생성 범위 안에 있어야 합니다. **B → A 복사**를 누르면 같은 체형과 착장을 양쪽에 입힙니다.
2. 오른쪽 인물의 아이템을 클릭하거나 **상의·하의·신발·머리·가방** 탭을 선택합니다. 상의 8종, 하의 7종, 신발 4종, 머리 액세서리 3종, 핸드백 1종을 입히거나 **벗기**로 해제합니다. 원피스나 망토를 선택하면 하의를 벗깁니다. 하의 탭에서 다시 조합할 수 있습니다.
3. 상·하의는 각각 색상과 S~XXL을 지정합니다. 가슴과 힙의 목표 여유량은 따로 유지되며 기본값은 가슴 18cm, 힙 8cm입니다. 목표를 0~45cm로 입력한 뒤 **가까운 사이즈**를 누릅니다. [선택 코드](../examples/QuickStart/FitStudio.h)는 각 사이즈의 메시를 재고 목표와의 절대 차이가 가장 작은 옷을 고릅니다. 측정 불가인 사이즈는 제외하고 동률이면 작은 쪽을 택합니다. **데님 스커트**는 체형에 맞춰 폭이 정해집니다. 힙 여유량 추천은 숨겨지고 S~XXL로 길이만 조절합니다.
4. 하단에서 **서기·걷기·달리기·앉기**를 선택하거나 `0`·`1`·`2`·`3`을 누릅니다. `P`로 일시정지·재개합니다. 걷기와 달리기는 반복하며, 앉기는 마지막 자세를 유지합니다. 정지 후 **다시 재생**을 누르면 처음부터 앉습니다. [동작 처리](../examples/QuickStart/FitMotion.h)는 B에 적용하며 A는 서 있는 기준을 유지합니다.
5. `V`로 두 착장을 90°씩 돌리고 `C`로 선택한 옷의 색을 바꿉니다. `R`은 초기화합니다. 치수선은 서 있는 자세에서 측정 높이를 표시합니다. 재생 중에도 표는 기준 자세에서 계산한 값입니다. 앞이 열린 망토처럼 가슴둘레를 잴 수 없는 옷은 해당 부위의 자동 추천을 생략합니다.

[걷기](../examples/QuickStart/reference/fit-walk.png) · [달리기](../examples/QuickStart/reference/fit-run.png) · [앉기](../examples/QuickStart/reference/fit-sit.png) · [별도 동작 검수 뷰어](../examples/QuickStart/WardrobeFitting.cpp)

피팅룸은 [인체 애니메이션 팩](#인체-애니메이션-팩)에서 `Walking`, `Slow Run`, `Stand To Sit`을 이름으로 선택합니다. 실행 전에 `MINVEX_HUMAN_ANIMATION_DIR`에 원본 FBX 폴더를 지정할 수 있습니다. 빠진 동작은 같은 세 동작을 Minvex 인체에 맞춰 근사한 [내장 곡선](../examples/QuickStart/FitPlayback.h)으로 채웁니다. SDK에 원본 FBX는 포함되지 않습니다.

걷기와 달리기는 한 주기의 수평 순이동만 제거합니다. 앉을 때는 골반이 뒤로 움직이는 경로에 맞춰 의자를 배치하고, 손의 수평 위치를 유지하면서 무릎과 옷에 닿는 높이를 조정합니다. 가방을 든 손에는 무릎 접촉을 적용하지 않습니다.

`minvex_fitting --check-catalog`는 창 없이 동봉된 카탈로그와 실제 착장 소스의 일치, 탈의·복사·초기화와 재생 전환을 검사하고 각 동작의 출처(`local FBX` 또는 `embedded`)와 길이를 출력합니다. 장면 검증의 보행 주기와 발 이동 기준은 기본 세 동작에 맞춰져 있습니다. 다른 클립으로 교체하면 [측정 기준](../examples/QuickStart/scenes.json)도 함께 조정하세요.

**사이즈표 내보내기**는 `minvex_fitting --size-chart sizes.csv`로 실행합니다. 창을 열지 않고 기본 남녀 체형과 상의 8종·하의 7종의 S~XXL 조합을 계산합니다. CSV에 어깨폭, 신체와 의상의 둘레, 여유량, 총장, 소매와 인심을 cm로 씁니다. 측정할 수 없는 곳은 빈칸입니다. 같은 경로로 실행하면 파일을 덮어씁니다.

`minvex::fit_review`를 링크하고 `<minvex/FitReview.h>`를 포함합니다. 사이즈별 **기준 자세의 여유량**은 `lv::MeasureGarment`로 비교하고, 착용자가 움직일 때의 **현재 표면 관통**은 `lv::ReviewOutfit`으로 확인합니다.

`lv::GarmentMeasurements lv::MeasureGarment(const lv::ModelHandle& garment)`에는 `MakeGarmentModel`의 반환값이나 착용 중인 의상의 `scene.GetObject(worn).Model`을 전달합니다. 결과는 `Chest`(가슴), `Waist`(허리), `Hips`(엉덩이) 세 부위의 `lv::FitSection`을 값으로 담습니다.

`LengthCm`은 어깨 윗선 또는 허리선에서 밑단까지의 총장, `SleeveLengthCm`은 위팔 관절부터 T자 자세의 팔 축으로 잰 좌우 소매 길이의 평균, `InseamCm`은 가랑이에서 바짓단까지의 인심입니다. 세 값은 기준 자세의 렌더 메시에서 추정한 `std::optional<float>`이며 단위는 cm입니다. 해당 부위가 없거나 계산할 수 없으면 값이 비어 있습니다.

| `lv::FitSection` 필드 | 의미 |
| --- | --- |
| `float HeightMeters` | 착용자 모델 좌표계에서 수평 단면의 높이(m) |
| `float BodyCm` | 생성 인체는 자동값까지 반영한 `HumanBody::Measurements`의 기준 둘레(cm). 호환 리그를 가져온 경우 관절 높이에서 신체 메시로 추정한 둘레(cm) |
| `std::optional<float> GarmentCm` | 같은 높이에서 피팅된 의상 메시의 추정 둘레(cm) |
| `std::optional<float> EaseCm` | `GarmentCm - BodyCm`(cm). 음수이면 해당 단면의 의상 둘레가 신체 기준 둘레보다 작음 |

```cpp
#include <minvex/FitReview.h>

std::optional<float> HoodieChestEaseCm(const lv::ModelHandle& body, float size) {
    lv::GarmentSpec spec;
    spec.Style = lv::GarmentStyle::Hoodie;
    spec.Fit.Size = size; // S = -1, M = 0, L = 1, XL = 2, XXL = 3
    const auto garment = lv::MakeGarmentModel(body, spec);
    return lv::MeasureGarment(garment).Chest.EaseCm;
}
```

단면 중심에서 128방향으로 처음 만나는 표면을 찾고 팽팽한 줄자처럼 주름을 가로질러 둘레를 추정합니다. 가슴은 겨드랑이 아래의 몸통 폭도 참고해 소매 영향을 줄입니다. 의상이 해당 높이에 닿지 않거나 열린 단면 때문에 표면을 찾지 못하면 `GarmentCm`과 `EaseCm`이 모두 비어 있습니다. 이 부위는 사이즈 비교에서 제외합니다. 피팅된 의상이 아닌 모델을 전달하거나 착용자의 신체 단면을 측정할 수 없으면 `std::invalid_argument`가 발생합니다.

장면의 배율, 애니메이션, 천 시뮬레이션은 측정값에 영향을 주지 않습니다. `FollowBody=true`이면 체형에 맞춘 결과를 측정합니다. 같은 패턴을 여러 체형에 대조할 때는 `FollowBody=false`로 설정하고 같은 기준 체형과 사이즈를 사용합니다. 여유량만으로 재단 전 원단의 치수, 착용 압력이나 동작 중의 간섭을 판단할 수 없습니다.

`ReviewOutfit(scene, garments, toleranceMeters)`는 한 착용자의 서로 다른 의상 1–8개를 검사합니다. 의상별 적용 피팅 조건, 현재 포즈 또는 천 표면의 관통 샘플과 최대 깊이, 의상 쌍마다 교차 수와 표시용 선분을 반환합니다. 기본 인체 표면 허용 오차는 1 mm입니다. `DrawFitReview(review, draw)`는 의상별 깊은 관통 샘플 최대 96개와 교차 선분을 월드 좌표로 그립니다. 호스트는 기존 Standalone·Embedded 디버그 드로우 API로 표시합니다. Scene 조회는 소유 스레드에서 실행합니다.

`minvex_fit_review --sizes S L --output ./fit-review`는 자세별 BMP와 `fit-review.csv`를 저장합니다. `--body female`로 체형을, `--pose seated`로 자세를 제한합니다. `--output`을 생략하면 직접 조작하는 창에서 결과를 확인합니다.

비교 예제는 두 개의 동일한 인체에 고정 패턴 후디와 와이드진을 서로 다른 사이즈로 입혀 서기, 앉기, 걷기 자세에서 검사합니다. 출력 모드는 모든 자세에 같은 카메라를 사용하며 캡처에 좌우 사이즈를 표시합니다. CSV의 깊이는 mm로 기록하며, 교차 수는 두 옷 표면의 삼각형 쌍을 기준으로 집계합니다. [피팅 검수 예제](../examples/QuickStart/FitReview.cpp)

### 천 시뮬레이션

`Scene::SetCloth(id, pins, material)`은 메시 인스턴스에 CPU 천 시뮬레이션을 연결합니다. `minvex::scene`에 포함되며 Standalone Viewer와 Embedded Renderer에서도 같은 API를 사용합니다. `ClothMaterial`은 면밀도(kg/m²), 늘어남과 휘어짐의 유연성, 감쇠, 공기 저항, 충돌 두께(m)와 마찰을 제어합니다. 기본값은 면밀도 0.20kg/m²를 사용합니다. 기존 `MaterialAsset`의 색과 텍스처가 변형된 표면에 적용되며, 앞뒤가 보이는 원단에는 `DoubleSided`를 켭니다.

의상은 미터 기준의 인덱스 삼각형 메시를 사용합니다. 바인딩 대상 모델에는 정적 렌더 파트와 프리미티브가 각각 하나 있어야 하며, 해당 메시에서 스키닝과 모프를 사용하지 않습니다. 삼각형 면적이 양수이고 공유 변에서 정점 감기 순서가 일관되어야 합니다. 서로 이어져야 할 솔기는 정점을 공유하거나 `WeldSeams=true`를 사용해 위치가 정확히 일치하는 정점만 연결합니다. UV와 정점 색은 원본 순서를 유지합니다. 핀은 원본 정점 번호이며 같은 시뮬레이션 정점을 두 번 지정할 수 없습니다. 핀을 생략하면 천 전체가 자유롭게 움직입니다.

아래에서 `cape`는 `Scene::AddModel()`로 만든 의상 객체이고 핀 번호는 모델의 목·어깨 부분을 가리킵니다.

```cpp
#include <minvex/Scene.h>
#include <array>

const std::array<std::uint32_t, 2> shoulderPins{12, 18};
lv::ClothMaterial cotton;
cotton.WeldSeams = true;
scene.SetCloth(cape, shoulderPins, cotton);

auto material = scene.GetMaterial(cape, 0);
material.DoubleSided = true;
scene.SetMaterial(cape, 0, material);

lv::ClothEnvironment air;
air.WindVelocity = {1, 0, -3};
air.GroundHeight = 0;
air.Capsules.push_back({{0, .90f, 0}, {0, 1.42f, 0}, .18f});
scene.SetClothEnvironment(cape, air);
```

- 핀은 객체의 부모와 소켓을 포함한 변환을 따릅니다. 서로 다른 관절을 따르게 하려면 프레임마다 `SetClothPinTargets()`에 핀 등록 순서의 월드 좌표를 전달합니다. 빈 span은 기본 동작으로 되돌립니다. 강제로 옮긴 핀의 목표는 해당 호출에서 실행하는 하위 단계에 걸쳐 보간합니다.
- 강제력과 캡슐은 월드 좌표를 사용합니다. 관절이 있는 캐릭터는 앱이 최신 캡슐 끝점과 핀 목표를 설정합니다. 캡슐 끝점이 같으면 구로 취급합니다. 바람은 월드 m/s이며 수직·수평 방향을 모두 사용할 수 있습니다. 기본 중력은 `{0, -9.80665f, 0}`m/s²입니다.
- `UpdateCloth()`는 1/120초 고정 간격으로 실행합니다. 호출당 최대 0.1초를 누적하며 초과 시간은 버립니다. 0초는 진행하지 않습니다. Viewer는 기본적으로 `OnFrame` 뒤에 진행하며 `ViewerRunOptions::AdvanceCloth=false`로 직접 제어할 수 있습니다. Embedded는 `Update(scene, dt)`에서 진행하고 `Render()`는 현재 스냅샷을 사용합니다.
- `GetClothSurface()`는 월드 공간 정점·법선과 경계를 담은 읽기 전용 소유 스냅샷을 반환합니다. 이전 스냅샷은 Scene이 다음 상태를 발행하거나 제거돼도 읽을 수 있습니다. 연결이 없으면 빈 핸들을 반환합니다. 렌더링, 그림자, 표면 피킹과 경계는 변형된 LOD0 형상을 사용합니다. Scene과 모델은 기존 소유 스레드·불변 에셋 계약을 따릅니다.
- 시뮬레이션용 저해상도 메시를 쓰는 착용 의상은 최종 렌더 삼각형에서도 몸과 안쪽 레이어의 접촉을 보정합니다. 몸에서 천을 밀어낼 때 솔기를 공유하는 이웃 삼각형과 안쪽 레이어의 교차를 확인합니다. 상자 충돌체가 없는 장면에서도 작동합니다. 피팅을 검수할 때는 같은 자세에서 `scene.InspectGarmentContact(worn, 0.f).MaxDepth`로 표본의 미터 단위 최대 관통 깊이를 읽고, `scene.InspectGarmentLayerContact(worn, inner).CrossingCount`로 두 의상 사이의 교차를 확인합니다. 기본 허용오차 1mm를 사용한 보고서에서 최대 깊이 0은 1mm를 넘는 표본이 없다는 뜻입니다.
- 미리보기와 정밀 모드는 상하의가 겹치는 곳에서 현재 프레임의 하의 표면으로 밑단을 피팅하고 렌더 삼각형 교차를 검사합니다. 밑단의 정점을 옮길 때는 같은 정점을 공유하는 면도 함께 검사합니다. 미리보기 `scene.SetClothRenderMeshRefinement(false)`는 입자 충돌, 정점 피팅과 상자 충돌을 사용합니다. `true`로 전환하면 다음 시뮬레이션 단계에서 인체 및 다른 의상 레이어에 대한 렌더 삼각형 보정도 적용합니다. 새 Scene의 기본값은 `true`이며 이 실행 설정은 Scene 파일에 저장하지 않습니다. 두 경로의 비용은 같은 장면과 동작에서 `minvex_wardrobe --benchmark run`과 `minvex_wardrobe --benchmark run --preview`로 비교할 수 있습니다.
- `GetClothMotion()`은 마지막으로 진행한 `UpdateCloth()`의 모든 하위 단계에서 측정한 최대 정점 속도(`PeakSpeed`, 월드 m/s)와 최대 속도가 30mm/s 이하로 연속 유지된 시뮬레이션 시간(`SlowSeconds`)을 반환합니다. 핀도 측정에 포함합니다. `IsSettled()`는 이 상태가 0.5초 이상 지속되었을 때 참입니다. 하위 단계가 실행되지 않으면 직전 값이 유지되며, 새 바인딩과 `ResetCloth()`는 이력을 초기화합니다. 천 바인딩이 없으면 빈 `std::optional`을 반환합니다.
- `PeakPublishedDisplacement`는 마지막으로 진행한 호출 전후의 발행 메시에서 같은 정점을 비교한 최대 이동 거리(월드 m)입니다.
- `UpdateCloth(dt, timing)`은 호출마다 `ClothUpdateTiming`을 초기화하고 인체 충돌면 준비와 입자 접촉(`BodyCollisionMs`), 겹 의상 충돌과 허리 피팅(`LayerCollisionMs`) 등에 걸린 시간을 작업별로 합산합니다. 단위는 ms입니다. 병렬 작업은 시간이 겹칠 수 있고 최종 렌더 삼각형의 관통 보정 등은 이 항목들에 포함되지 않습니다. 전체 비용은 `UpdateCloth` 호출 전후의 경과 시간으로 측정하세요. `minvex_wardrobe --benchmark run`과 `--benchmark sit`은 각각 달리기와 앉기에서 이 경과 시간과 프레임 시간의 95백분위수를 출력합니다.
- `ResetCloth()`는 현재 객체 변환에서 정지 상태의 메시를 다시 만듭니다. 바람·충돌체·핀 목표 설정은 유지되고 다음 단계부터 적용됩니다. `ClearCloth()`, 대상 모델 교체와 객체 제거는 바인딩을 해제합니다.
- `Scene::ResetOutfitCloth(ObjectId wearer)`는 선택한 착용자에게 연결된 천을 현재 자세로 재설정하고 렌더용 표면을 갱신합니다. `Scene::UpdateOutfitCloth(ObjectId wearer, double deltaSeconds)`는 해당 착용자의 의상만 진행합니다. 0초는 상태를 유지합니다. 두 함수는 Scene 소유 스레드에서 유효한 착용자 ID로 호출하세요. 호환되지 않는 모델은 `std::invalid_argument`입니다. 다른 착용자를 정지시켜 비교할 때는 `ViewerRunOptions::AdvanceCloth=false`로 전체 자동 갱신을 끕니다.

한 장면당 천 16개, 인스턴스당 원본 정점 8,192개, 삼각형 16,384개, 캡슐 16개, 하위 단계당 1–16회 반복을 허용합니다. 입력 월드 좌표는 축별 ±1,000,000m, 중력은 ±1,000m/s², 바람은 ±100m/s입니다. 잘못된 형상·핀·시간·재질과 한도 초과는 `std::invalid_argument`로 보고합니다. 상세 재질 필드와 기본값은 공개 헤더를 참조합니다. [Cloth.h](../include/minvex/Cloth.h)

핸드백은 `Scene::UpdateCloth`의 1/120초 고정 단계에서 중력과 관성에 따라 움직입니다. `HasGarmentDynamics()`는 천이나 핸드백을 갱신할 수 있는지, `IsHandbagHeld(id)`는 손잡이를 실제로 잡고 있는지 반환합니다. 후자는 존재하지 않는 객체에 `std::invalid_argument`를 발생시킵니다. 오른손의 `Index1.R`~`Index3.R`, `Middle1.R`~`Middle3.R`, `Palm.R` 관절에서 파지를 판정합니다. 손을 펴면 가방이 떨어지고, 다시 잡으려면 손잡이 가까이에서 손가락을 굽혀야 합니다. 떨어진 가방의 바닥은 월드 Y=0입니다. 파지와 낙하 속도는 런타임 상태입니다. 가방 몸체와 손잡이는 보이는 천의 정점과 모서리 중점에 접촉하며 양쪽에 질량에 따른 보정을 적용합니다. `ClothUpdateTiming`의 `BagGarmentPairs`, `BagOverlappingPairs`, `BagSamplesConsidered`, `BagNarrowTests`, `BagContacts`, `BagCollisionMs`로 단계별 후보 수와 충돌 처리 시간을 확인할 수 있습니다.

충돌은 이산적으로 계산합니다. 일반 천에는 캡슐·수평 바닥과 현재 소스의 월드 X/Y/Z 축 정렬 박스를, 기본 인체에 착장한 상·하의에는 본을 따르는 캡슐과 자세를 적용한 인체 메시를 사용합니다. 천 시뮬레이션을 사용하는 상의는 착장 순서와 관계없이 같은 착용자의 보이는 하의를 안쪽에 둡니다. 사용자 정의 의상은 `GarmentSpec::Region`으로 상의와 하의를 지정합니다. 앉을 때 상의 밑단은 골반과 허벅지 자세에 맞춰 하의의 변형된 표면을 따릅니다. 하의만 천 시뮬레이션을 끄면 상의는 스키닝된 하의 표면을 따르고, 두 의상 모두 천을 사용하면 기본으로 양방향 충돌을 계산합니다. 같은 부위에 여러 겹을 입힐 때는 안쪽 의상을 먼저 생성한 뒤 바깥 의상의 `ClothEnvironment::CollideWithInnerGarments`를 켭니다. 기본 단방향 모드는 바깥쪽 가동 정점과 안쪽 원단의 직전 스냅샷을 사용합니다. `ShareLayerCorrection`도 켜면 두 의상에 공통으로 실행되는 1/120초 하위 단계에서 양쪽 가동점에 역질량에 따른 보정을 나눕니다. 접촉 후보에는 양쪽 열린 가장자리 중점이 포함됩니다. 바깥을 향하는 면 감기 순서가 필요하며, 기본 와이드진의 허리단은 아래 솔기를 기준으로 움직입니다. 빠른 동작이나 큰 관통에서는 교차가 남을 수 있습니다. 천 자체 충돌, 연속적인 삼각형 대 삼각형 충돌 검출, 임의 삼각형 충돌체는 지원 범위 밖입니다. 의상 레시피가 재생성하는 착장 바인딩 외의 천 환경은 앱에서 다시 설정합니다. [망토 Quick Start](../examples/QuickStart/Cloth.cpp)

`ClothEnvironment::Boxes`에 월드 미터 단위 `Bounds`를 최대 `MaxClothBoxes`(16개)까지 제공합니다. 각 축의 최솟값은 최댓값보다 작고 모든 좌표는 유한하며 ±1,000,000m 범위에 있어야 합니다. 잘못된 박스나 한도 초과는 `std::invalid_argument`를 발생시키며 기존 환경을 유지합니다. 박스 접촉은 가동 천 입자에 두께·마찰을 적용합니다. 시뮬레이션 프록시가 있는 카탈로그 의상은 발행 메시의 인체·겹 의상·박스 접촉도 보정하며, 박스를 통과하는 정점 이동은 들어온 면에서 제한합니다. 자세 가이드와 핀이 고정되고 바람이 없으면 접촉 제약에 따른 진동을 감쇠합니다. 박스 환경은 런타임에서 설정합니다. [Cloth.h](../include/minvex/Cloth.h)

### 지형 격자와 측량

`minvex_survey`에서 `O`로 상면과 원근을 전환하고 `Shift+클릭`으로 두 점을 선택합니다. `Backspace`로 측정점을 지웁니다. 기본 고산 장면에서 `C`는 10m 간격의 등고선을, `W`는 호수를 켜거나 끕니다. 표고가 알려진 [SurveySlope.csv](../examples/assets/SurveySlope.csv)로 [기준 거리](#예제별-동작-기준)를 확인할 수 있습니다.

`minvex::assets`의 `TerrainGrid`는 열·행, X·Z 간격(미터), `SurveyPoint` 원점과 행 우선 `double` 표고를 소유합니다. 로컬 +X는 easting, +Z는 northing, +Y는 원점 위의 표고입니다. `MakeTerrainModel()`은 같은 격자를 로컬 float 메시와 불변 표고 스냅샷으로 복사합니다. `Scene::AddModel()`로 배치하고 편집 후 `Scene::SetModel()`로 새 스냅샷을 게시합니다. `Sample()`과 `Contours()`가 메시와 같은 셀 대각선을 사용합니다. `SampleTriangle()`에는 필터링된 지형 적중의 `Triangle`과 `Barycentric`을 전달해 원본 좌표계의 점을 복원합니다. `MeasureSurvey()`는 수평 거리, 부호 있는 표고 차이 및 3차원 직선 거리를 반환합니다.

`LoadTerrainCsv()`는 `easting,northing,elevation` 헤더와 누락·중복 없는 직사각형 정규 격자를 읽습니다. 행 순서는 자유입니다. 최소 easting·northing·elevation을 로컬 원점으로 사용합니다. `LoadTerrainHeightmap()`은 8/16비트 회색조 PNG를 읽어 검정(샘플 값 0)을 로컬 0, 최대 표현값을 `heightRange`에 대응시키고 첫 행을 로컬 Z=0에 놓습니다. 파일당 32 MiB, 격자당 262,144개 표본, 그리드 간격 최소 0.00001m, 로컬 폭·깊이 최대 10,000,000m와 로컬 표고 ±10,000,000m를 지원합니다. 3×3 이상에서 `GenerateMountain()`은 고정 시드로 지정한 최고 높이까지 표고를 재생성하고 `ApplyBrush()`는 Raise/Lower/Smooth를 적용합니다. 등고선 간격은 로컬 표고 원점을 기준으로 하며 최대 65,536개 선분을 반환합니다.

독립 격자는 각각 호출 스레드에서 편집하고 게시한 `ModelHandle`은 읽기 전용으로 사용합니다. 잘못된 수치·레이아웃은 `std::invalid_argument`, 표고 인덱스 범위 초과는 `std::out_of_range`, 등고선 예산 초과는 `std::length_error`입니다. Editor의 **Window → Terrain**은 브러시 드래그를 Undo 한 단계로 묶고, Edit 중에 등고선과 측정 표고를 갱신합니다. Scene은 지형 격자를 v14 이상에 저장하고 기존 v1–v13도 읽습니다. [Terrain.h](../include/minvex/Terrain.h) · [측량 Quick Start](../examples/QuickStart/Survey.cpp)

현재 소스와 이 소스에서 설치한 SDK의 고산 지형을 바로 편집하려면 Editor의 **Open Scene**으로 [AlpineSurvey.mvxscene.json](../examples/assets/AlpineSurvey.mvxscene.json)을 엽니다. 2m 간격의 257×225 격자, 네 표면 레이어, 카메라, 동적 하늘과 수면(로컬 Y=18m)이 한 파일에 들어 있습니다. 측정 입력과 등고선 표시는 `minvex_survey` 실행 예제에서 제공합니다. 현재 소스의 `minvex_survey --save-scene <경로>`로 시작 장면을 다시 만들 수 있습니다. 이 파일에는 수면을 읽을 수 있는 Scene v29 이상이 필요합니다. [측량 첫 화면](../examples/QuickStart/reference/alpine-survey.png)

### 지형 표면과 Splatmap

일반 모델은 `ImageAsset`의 RGBA8 픽셀, `TextureAsset`의 랩·필터·밉맵 설정과 `MaterialAsset`의 텍스처 슬롯을 사용합니다. 렌더러는 색·발광 맵을 sRGB, 노멀·금속도·거칠기·오클루전 맵을 선형 데이터로 업로드합니다. 지형은 `TerrainSurface`를 설정하면 별도의 선형 RGBA 가중치 맵으로 네 레이어의 색과 거칠기를 섞습니다. 가중치는 로컬 XZ 평면에 있고 각 타일은 `TileMeters`마다 반복됩니다. B 레이어의 타일은 로컬 법선에 따라 XZ·XY·ZY 투영을 혼합해 가파른 면에서도 높이 방향으로 반복됩니다. 표면을 지정하지 않은 지형은 높이에 따른 정점 색을 사용합니다. [Terrain.h](../include/minvex/Terrain.h) · [Asset.h](../include/minvex/Asset.h)

```cpp
#include <minvex/Terrain.h>

auto grid = lv::MakeTerrainDraft({65, 65, 1, 1}, lv::TerrainSurfacePreset::Woodland);
grid.GenerateSplatMap({.RockSlopeDegrees = 38, .HighElevation = .8, .PatchMeters = 7, .Seed = 17});
grid.ApplyPaint({.Layer = 1, .X = 23, .Z = 19, .Radius = 3, .Opacity = .8});
scene.AddModel(lv::MakeTerrainModel(grid));
```

- `MakeTerrainSurface()`와 `SetSurface()`는 기존 격자의 높이를 유지하면서 표면을 설정합니다. `GenerateSplatMap()`은 가중치 맵을 다시 쓰며, 기본 지면 R, 패치 G, 경사 B와 높은 지대 A를 채웁니다. 높이 편집 뒤 기존 그림을 유지하거나 명시적으로 다시 생성할 수 있습니다. `ApplyPaint()`는 로컬 X/Z 미터 기준의 브러시를 적용하고 가중치가 바뀌었는지를 반환합니다.
- `SetSurfaceLayer()`로 타일과 속성을 바꾸고, `LoadTerrainTile()`로 사용자 PNG를 읽습니다. 틴트는 채널별 0–2, 타일 반복은 0.02–10,000m, 거칠기는 0.045–1입니다. 타일의 RGB를 사용합니다. 타일을 공유할 경우 게시 후 픽셀을 불변으로 유지합니다.
- `TerrainLayer::Variation`은 0–1 범위입니다. 양수면 지형 로컬 좌표에 고정된 삼각 격자의 세 꼭짓점에서 타일의 오프셋·회전·스케일을 혼합합니다. 알베도와 노멀은 같은 좌표를 샘플링합니다. 방향이나 줄눈의 정렬을 유지할 레이어는 0으로 둡니다.
- `TerrainLayer::NormalStrength`는 0–2 범위입니다. 양수면 `NormalImage`의 선형 탄젠트 공간 RGB를 적용하며, 이미지를 지정하지 않으면 `Pattern`의 세부 높이에서 생성한 노멀을 씁니다. 양의 Y는 타일의 V가 증가하는 방향입니다. `LoadTerrainTile()`로 노멀 PNG의 픽셀을 읽을 수 있습니다. 각 레이어의 노멀은 Splatmap 가중치로 섞이며 B 레이어의 노멀은 삼면 투영을 따릅니다.
- `TerrainGrid::MakeMesh()`는 X/Z 방향의 높이 차이를 실제 격자 간격으로 나눠 기하 노멀을 계산합니다. 내부는 중심 차분, 가장자리는 단측 차분을 사용합니다. 렌더러는 월드 공간 기하 노멀에 타일의 회전과 스케일을 반영한 표면 기울기를 합성합니다. **Normal**은 기하 노멀을, **Shading Normal**은 재질 노멀까지 적용한 렌더링 입력을 보여줍니다.
- `LoadTerrainSplatMap()`은 RGBA PNG를 읽습니다. PNG 첫 행은 로컬 Z=0 쪽이며 R/G/B/A가 레이어 0/1/2/3의 가중치입니다. `SetSplatMap()`은 합계를 픽셀당 255로 정규화하고 합이 0인 픽셀에는 R을 채웁니다. 가중치 맵은 각 축 2–256픽셀, 레이어의 색상·노멀 타일은 각 축 2–512픽셀입니다. 한 축이 256픽셀을 넘는 타일은 Scene v29에 저장합니다. 두 해상도 모두 높이 격자 크기와 독립적입니다. `ClearSurface()`로 높이 색상 모드로 돌아갑니다.
- 잘못된 이미지·수치는 `std::invalid_argument`, 시작 표면 없이 가중치나 레이어를 변경하면 `std::logic_error`, 레이어 인덱스 범위 초과는 `std::out_of_range`가 발생합니다. Scene v25는 표면 설정, 최종 가중치와 사용자 색상 타일을 내장합니다. Scene v26은 레이어별 노멀맵, 노멀 강도와 반복 완화 설정을 추가합니다. v25는 두 강도를 0으로 복원합니다. `TerrainSplatRules`는 가중치 생성 입력으로 사용됩니다.

### 물리 실험

`minvex_physics_lab`은 한 실험대에서 낙하·충돌·마찰을 2초간 동시에 측정합니다. `Space`는 시작·일시정지·다시 재생, `N`은 한 틱 진행 후 정지, `T`는 1배·0.25배 재생, `R`은 초기화입니다. `1`·`2`·`3`은 각각 낙하탑·충돌 레일·마찰 레일을 확대하고 `Home`은 전체를 보여 줍니다. [조작 코드](../examples/QuickStart/PhysicsLab.cpp) · [물리 API](#상자-받침과-중력-미리보기)

[PhysicsLab.h](../examples/QuickStart/PhysicsLab.h)의 `physics_lab::Setup()`은 모델 키와 강체 상자를 짝지은 9개 항목을 반환합니다. 고정 받침 4개와 이동 물체 5개의 로컬 경계는 각 `RigidBox::HalfExtents`에 맞췄습니다. `Lab::Advance`는 입력한 초를 누적하고 1/240초마다 `lv::StepRigidBoxes`를 호출합니다. `G`를 누르면 같은 시각까지 기본 중력 9.80665 m/s² 또는 그 절반으로 다시 계산합니다. 재생 속도 변경은 중력이나 계산 간격에 영향을 주지 않습니다.

```cpp
#include "PhysicsLab.h"

lv::Scene scene;
physics_lab::Lab lab;
lab.Build(scene);
lab.Advance(scene, 2.0);
const auto normal = lab.Read();
lab.Reset(scene, true);
lab.Advance(scene, 2.0);
const auto half = lab.Read();
```

| `Lab::Read()` 결과 | 시작 조건과 측정 기준 | 1 g와 0.5 g에서의 예제 값 |
|---|---|---|
| `DropTime` | 1 kg 물체 바닥과 받침 사이 1.25 m. 처음 접촉한 틱의 시간(s) | 약 0.504 s와 0.713 s |
| `ImpactTime` | 마찰 없는 레일에서 1 kg 물체가 2 m/s로 출발해 1.16 m 떨어진 정지 상태의 2 kg 물체에 닿는 시각 | 둘 다 약 0.583 s |
| `MomentumError` | 두 물체의 X축 운동량 합과 초기 2 kg·m/s 차이의 최대 절댓값 | 둘 다 0.0001 kg·m/s 미만 |
| `SmoothTravel`·`RoughTravel` | 두 물체의 초기 속도는 2.2 m/s, 각 레일과 물체의 마찰계수는 각각 0.10·0.50. 2초간 X축으로 이동한 거리 | 1 g에서 약 2.62 m와 0.55 m, 0.5 g에서 약 3.51 m와 1.09 m |

접촉 전에는 두 시각이 0입니다. 충돌은 반발계수 0인 비탄성 충돌입니다. `--exercise`는 낙하 시간과 위치, 충돌 순서와 운동량, 두 중력에서의 마찰 거리와 초기화를 확인합니다. [검사기의 허용 범위](../examples/QuickStart/scenes.json)에서 `extraTravel`은 기본 중력에 비해 절반 중력에서 마찰계수 0.10인 물체가 더 이동한 거리이며, 0.85~0.93 m입니다.

### 상자 받침과 중력 미리보기

`find_package(Minvex CONFIG REQUIRED COMPONENTS physics)`와 `minvex::physics`로 CPU 기능을 연결합니다. `MINVEX_BUILD_PHYSICS=OFF`로 이 컴포넌트를 생략할 수 있습니다. `RigidBox`는 중심 위치, 회전 쿼터니언, 로컬 반길이, 질량(kg), 마찰계수, 월드 선속도(m/s)와 각속도(rad/s)를 담습니다. 질량이 0이면 위치와 회전이 고정되고 입력 속도는 시뮬레이션에서 무시됩니다. 양의 질량은 균일 밀도의 상자로 해석합니다.

`StepRigidBoxes()`는 호출당 최대 256개 상자를 0–1초 동안 계산합니다. 0초는 자세를 진행하지 않고 접촉을 조회합니다. 기본 중력은 Y축 아래로 9.80665m/s²이며, 최대 1/240초 간격으로 이산 충돌을 계산합니다. 정적·동적 및 동적·동적 상자의 면·모서리 접촉에서 선운동량과 각운동량을 교환합니다. 쿨롱 마찰계수는 두 상자 계수의 기하평균이며, 충돌의 반발계수는 0입니다. 접촉 데이터는 마지막 하위 단계의 상자 인덱스, 접촉점, 첫 상자에서 두 번째 상자로 향하는 법선과 겹침 깊이를 포함합니다. 고속 또는 매우 얇은 상자의 연속 충돌 검사는 지원 범위 밖입니다.

시뮬레이션 결과는 입력 순서를 유지하는 독립 복사본입니다. 다음 단계에 결과의 `Boxes`를 전달하면 재생을 이어갈 수 있습니다. 렌더링 세션과 관계없이 호출 스레드에서 동기 실행합니다. 잘못된 수치·형상은 `std::invalid_argument`, 상자 수 초과는 `std::length_error`, 결과 좌표·속도가 float 범위를 벗어나면 `std::overflow_error`입니다. 적재 Quick Start는 별도 궤적을 청록색 윤곽으로 재생하며, **Apply result**에서만 최종 위치·회전을 Scene에 게시합니다.

기존 `CheckBoxSupport()`는 축 정렬 상자의 수직 간격, 접촉 면적 비율 및 중심 투영의 접촉 여부를 반환합니다. `PreviewBoxGravity()`는 정지한 축 정렬 상자의 수직 미리보기를 제공합니다. 0–60초와 0–100m/s²를 지원하며, 이동 상자가 시작부터 다른 상자 내부와 겹치면 `std::invalid_argument`를 반환합니다. [Physics.h](../include/minvex/Physics.h) · [적재 Quick Start](../examples/QuickStart/LoadPlanning.cpp)

### 항만 경로 탐색

`minvex_route`는 한 변이 1 m인 19×11 격자에서 반경 0.39 m의 운반차를 이동시킵니다. 바닥을 클릭해 목적지를, `Shift`를 누른 채 클릭해 출발지를 고릅니다. 장애물과 겹치는 셀은 선택할 수 없습니다. `Space`로 출발·일시정지·재출발하며 `G`는 중앙 게이트, `B`는 우회로, `O`는 항만 시점과 상면 시점, `R`은 초기화입니다. [입력과 화면 피킹](../examples/QuickStart/Route.cpp) · [항만 모델](../examples/QuickStart/Port.h) · [시뮬레이션 API](#시뮬레이션-에이전트와-경로-탐색)

[RouteScene.h](../examples/QuickStart/RouteScene.h)는 `NavigationGrid::FindPath`에서 A*로 찾은 경로를 출발 전에 표시합니다. 이동 중에는 1/60초 간격으로 `Simulation::Step()`을 호출하고 `RemainingPath()`의 경유점을 장면에 표시합니다. `Distance()`는 현재 위치부터 남은 경유점을 따라 XZ 평면에서 잰 거리(m)입니다.

```cpp
#include "RouteScene.h"

lv::Scene scene;
route::RouteScene port;
port.Build(scene);
const double initial = port.Distance();
port.Advance(scene, 1.0);
if (port.SetGate(scene, true)) {
    port.Advance(scene, 1.0 / 60.0);
    const double remaining = port.Distance();
}
```

| 기본 경로에서 실행한 조작 | 관찰할 결과 |
|---|---|
| 출발 (−8, 0, 2) → 도착 (8, 0, −2) | 초기 경로 약 17.657 m. 출발 전에 중앙 게이트만 닫으면 약 21.071 m |
| 두 통로를 열고 1초 이동 | 속도 3 m/s, X좌표 −5 m |
| 이 위치에서 중앙 게이트를 닫고 한 틱 진행 | 위치를 유지한 채 `SolidBlocked`로 경로를 다시 계산합니다. 남은 우회 거리는 약 18.071 m입니다. |
| 우회로도 닫고 0.2초 진행 | `AgentStatus::Unreachable`이 되고 남은 경로가 비어 있습니다. |
| 우회로를 열고 8초 진행 | 운반차가 배송을 완료하고 `AgentStatus::Arrived`가 됩니다. |

`SetGate(scene, closed, index)`에서 중앙 게이트는 인덱스 0, 우회로는 1입니다. 운반차나 선택한 두 지점이 차단 구역과 겹치면 게이트를 닫지 않고 `false`를 반환합니다. `--exercise`는 이동 도중의 우회·차단·도착과 출발지·목적지 피킹 및 초기화를 확인합니다. [검사기의 허용 범위](../examples/QuickStart/scenes.json)는 게이트를 닫을 때 늘어난 거리(`extraDistance`) 3.41~3.42 m, 도착 오차(`goalError`) 1 mm 이하입니다.

### 시뮬레이션 에이전트와 경로 탐색

`minvex_factory`에서 바닥을 클릭해 목적지를 정합니다. **Close gate A/B**로 한 통로를 막으면 우회하고 두 통로를 막으면 대기합니다. **Add traffic**으로 이동 중 일시 정지와 재출발을 살펴보세요. **Patrol**과 **Random wander**로 행동을 바꾸고 **Pause**, **Step**, **Reset**으로 같은 동작을 재현합니다.

`find_package(Minvex CONFIG REQUIRED COMPONENTS simulation)`와 `minvex::simulation`을 사용합니다. `MINVEX_BUILD_SIMULATION=OFF`로 컴포넌트를 생략할 수 있습니다. Scene과 렌더러 없이 호출 스레드에서 실행되며, 시뮬레이션 결과를 Scene에 적용할 때는 호스트가 객체의 변환과 애니메이션을 갱신합니다. [공개 헤더](../include/minvex/Simulation.h) · [스마트 팩토리 Quick Start](../examples/QuickStart/Factory.cpp)

```cpp
#include <minvex/Simulation.h>

lv::Simulation sim(lv::NavigationGrid({16, 12, 1.0f, {}}));
lv::AgentBehavior behavior;
behavior.States.resize(1);
behavior.States[0].Action = lv::AgentAction::Move;
const auto robot = sim.AddAgent({2.5f, 0, 4.5f}, behavior);
sim.SetGoal(robot, {13.5f, 0, 4.5f});
sim.SetObstacle(1, {7, 2, 1, 5}); // ID, then X/Z and width/depth in cells
sim.Step(); // Repeat each fixed tick. The default interval is 1/60 s.
const lv::AgentSnapshot state = sim.GetAgent(robot);
```

- `NavigationGrid`는 미터 단위 XZ 평면 격자입니다. 월드 좌표의 Y는 격자의 높이로 투영합니다. 장애물을 셀 단위 직사각형으로 등록하며, 같은 ID를 쓰면 기존 장애물을 교체합니다. 겹친 장애물은 각각 제거해야 통로가 열립니다. 현재 소스의 `FindPath`는 사각형 발자국으로 직선 통행을 먼저 검사합니다. 직선이 막히면 셀 중심, 변 중점 및 격자 교차점의 A* 경로를 같은 발자국으로 검사해 정확한 목표 XZ까지 연결합니다. 끝점의 발자국이 막히면 `InvalidStart` 또는 `InvalidGoal`을, 탐색 격자에서 경로를 찾지 못하면 `Unreachable`을 반환합니다. 실패 시 `Blockage`에 막힌 끝점 또는 직선 시도의 첫 충돌 위치와 종류가 담깁니다.
- `AgentBehavior`는 초기 상태와 상태별 `Wait`, `Move`, `Patrol`, `Wander` 동작을 담습니다. 전이 조건은 경과 시간, 이동 상태, 앱에서 받은 Boolean 신호의 조합입니다. 우선순위가 높은 전이가 우선하고 동률은 선언 순서를 따릅니다. 한 틱에 한 번 전이합니다. 순찰은 도착 후 대기 시간을 적용하고 다음 지점을 반복합니다. 배회는 설정 반경 안에서 시드로 뽑은 셀 중심을 탐색하고 도달 가능한 경우에 목표로 확정합니다. 같은 초기 입력과 틱별 입력을 같은 실행 환경에서 반복하면 목표 선택과 상태 전이를 재현할 수 있습니다.
- `Simulation::Step`은 고정 시간으로 진행합니다. 틱마다 경로 요청 시작 수와 우선순위 큐에서 꺼내는 탐색 노드 수를 제한하며 남은 탐색은 후속 틱에 계속합니다. 기본 한도는 각각 8회와 256개입니다. 다음 이동 구간을 검사하고, 경로에 영향을 준 고정 장애물은 정지와 재탐색을 유발합니다. 우회로를 찾지 못하면 목적지를 유지하고 통행 변경 또는 재시도 시간에 다시 탐색합니다. `Transient` 장애물은 A* 점유도에서 제외하고 이동 중에는 정지시킵니다. 호스트가 `ReportPosition`에 실제 위치를 보내면 반복해서 진전이 없는 움직임을 `Stuck`으로 보고합니다. 같은 에이전트의 `ResetAgent`는 시작점, 초기 상태, 시드로 복원하고 목표·신호를 초기화합니다.
- `GetAgent`와 `RemainingPath`는 현재 상태, 목표, 차단 위치, 전이·경로 계산 이유와 남은 웨이포인트를 제공합니다. 반환한 참조와 뷰는 다음 변경 전에 사용하거나 복사합니다. 격자와 행동 정의는 시뮬레이션이 소유하며 IDs와 런타임 상태는 인스턴스 수명 안에서 사용합니다. 장면 파일에 시뮬레이션 상태를 저장하려면 호스트에서 입력과 상태를 관리합니다. 에이전트 간 점유는 호스트가 장애물로 전달할 수 있습니다.
- 첫 버전의 한도는 격자 한 변 256셀, 장애물 1024개, 에이전트 128개, 행동별 상태 64개와 전이 256개, 전이당 조건 16개, 순찰 지점 256개, 배회 시도 64회, 에이전트당 신호 64개입니다. 셀 크기는 0.01~1000m, 발자국 반경은 셀 크기의 16배까지, 틱은 0.001~0.25초입니다. 잘못된 설정·ID는 `std::invalid_argument`, 저장 용량 한도를 넘는 에이전트·장애물·상태·전이·순찰 지점은 `std::length_error`입니다. 이동 한도는 각 설정의 기본값을 따르며, 속도 0.001~1000m/s, 회전 0~1000rad/s, 도착 오차는 셀 크기의 1/4까지 지정할 수 있습니다.

### 에이전트 착석과 의상 검수

설치 SDK에는 `simulation`, `fit_review` 컴포넌트와 CMake 변수 `Minvex_GARMENT_POSE_SCENE_VERSION` 24 이상이 필요합니다. 로컬 **Walking**과 **Stand To Sit** FBX 파일이 있는 디렉터리를 `MINVEX_HUMAN_ANIMATION_DIR`로 지정합니다.

`minvex_seated_agent`는 `minvex::viewer`, `minvex::simulation`, `minvex::fit_review`를 연결합니다. `ViewerRunOptions`의 `AdvanceAnimations`와 `AdvanceCloth`를 끈 뒤 각 고정 틱에서 `lv::Simulation::Step()`, 월드 변환 적용, 자세 샘플링, [팔 IK](#런타임-두-뼈-ik), `Scene::UpdateCloth()` 순서로 호출합니다. 이 예제는 보행 중에는 골반의 수평 이동을 상쇄하고, 고정된 좌판에는 **Stand To Sit**의 마지막 골반 위치를 기준으로 높이와 깊이를 맞춥니다. 정지 자세에서 두 의상의 `GetClothMotion().IsSettled()`를 확인한 뒤 `lv::ReviewOutfit()`으로 현 상태를 검사합니다. 경로 화면에는 동일한 장면 치수에서 만든 장애물, 여유를 포함한 발자국, 차단 위치를 표시하고 유효하지 않은 목표는 이유를 표시합니다. [Quick Start](../examples/QuickStart/SeatedAgent.cpp)

`minvex_seated_agent --exercise`는 로컬 FBX와 카탈로그 의상 S·L로 재현합니다. 1m 통로를 지나면서 반경 0.26m에 0.05m 여유를 더한 발자국을 모든 이동 구간에서 검사합니다. 보행·무릎 굽힘·착석에서는 인체 관통 최대 20mm, 상하의 교차 0쌍, 좌판 관통 최대 1mm를 예제의 합격 기준으로 사용합니다. 착석 후 3초 안에 바지의 좌판 접촉 표본과 두 의상의 안정화를 모두 확인합니다. CSV에는 각 검사 시점의 관통 깊이·최심점 좌표·삼각형 번호·좌판 접촉 표본·천 속도와 안정화 여부를 기록하며 기준을 벗어나면 종료 코드 1을 반환합니다.

## Editor 문서 통합

[EditorDocument.h](../include/minvex/EditorDocument.h)의 `EditorDocument`는 Scene 편집 모델이며 `minvex::editor_document`로 연결함. `OpenModel/Open/Save`, `ImportModel/PlaceModel`, 선택·Transform·재질·Pose·Animation 편집을 제공함. `BeginEdit/CommitEdit/CancelEdit`로 연속 조작을 묶고 `Undo/Redo`로 복원함. 파일 대화상자·Hierarchy·Inspector·Gizmo·Timeline·UI Designer는 `minvex_editor` 애플리케이션에서 제공함.

애플리케이션에서 편집 UI를 구현할 때 `EditorDocument`로 Scene 변경을 적용하고 `GetScene()`의 결과를 Embedded renderer에 전달하여 표시함. 문서의 Animation은 `UpdateAnimations()`로 진행함. Standalone Viewer는 자신의 `GetScene()`으로 장면을 관리함. UI Canvas의 저장과 Undo/Redo는 Scene 문서와 독립적임.

`EditorDocument::SetModel(object, asset)`은 같은 문서 라이브러리의 `AssetId`를 객체에 지정합니다. ID 0은 모델을 분리합니다. 객체 ID·이름·계층·로컬 TRS·선택은 유지되며 교체 시 모델 애니메이션과 재질 override를 초기화합니다. 같은 모델 지정은 변경 없이 성공합니다. 잘못된 ID나 소켓·공유 Skeleton·Leader Pose와 호환되지 않는 교체는 실패하고 문서를 복원합니다. 성공한 변경은 Scene 저장과 Undo/Redo에 포함됩니다.

Editor의 **Surface Measure**는 `Scene::PickSurface`의 삼각형 적중으로 월드 위치를 기록합니다. 측정 위치는 클릭 시점에 고정되며 Scene 및 Undo 기록에 저장되지 않습니다. **Box Physics**의 상자 크기는 미리보기를 시작할 때의 모델 경계에서 구합니다. 콜라이더와 계산 결과는 편집 세션에만 유지되고, 적용한 객체 변환은 Scene에 저장됩니다. `MINVEX_BUILD_PHYSICS`를 켠 Editor 빌드에서 사용할 수 있습니다.
| **debug** · [Debug.h](../include/minvex/Debug.h) | `DebugView`, `DebugOptions`, `DebugDraw`, `RenderDebugInfo`. `InspectJoint()`, `InspectBoneInfluences()`. Viewer/Embedded의 `SetDebugOptions()`, `SetDebugDraw()`, `GetRenderDebugInfo()` |
| **optimization** · [Optimization.h](../include/minvex/Optimization.h) | `MeshOptimization`, `MeshOptimizationOptions`, `MeshLocalityStatistics`, `OptimizationStatistics`, `OptimizeMesh()`, `AnalyzeMeshLocality()`, `GenerateMeshLods()`, `SelectMeshLod()`, `TextureMipBytes()` |

## 메시 캐시·전송 최적화

`OptimizeMesh(mesh, lods={})`는 원본을 수정하지 않고 triangle 순서와 vertex 배치를 바꾼 독립 복사본을 반환함. Post-Transform Vertex Cache Optimization 뒤 Vertex Fetch Optimization을 수행하며 정점의 모든 속성·삼각형 winding·중복 삼각형·미사용 정점을 보존함. `VertexRemap[source]`는 결과 정점 번호인 전단사 매핑이며 반환된 base/LOD index는 이미 재매핑되어 있음. LOD는 최대 3개이고 입력 순서·Error를 유지함. triangle 순서는 보존하지 않으므로 triangle 순서에 의미를 부여하는 처리에는 별도 대응이 필요함.

`OptimizeMesh(mesh, lods, options)`의 `VertexCache / VertexFetch / CoarsestLodFirst` 기본값은 true임. fetch pass는 가장 적은 index의 LOD부터 정점을 모아 작은 LOD가 좁은 vertex 범위를 사용하게 함. base LOD의 fetch locality가 나빠질 수 있으며 `CoarsestLodFirst=false`로 base 우선 배치를 선택할 수 있음. `VertexFetch=false`이면 vertex 순서와 identity remap을 유지함.

`Overdraw`는 기본 false이며 불투명·정적 geometry에만 호출자가 선택함. cache pass 뒤에 실행하며 `VertexCache=true`가 필요함. `OverdrawThreshold`는 유한한 1..3, 기본 1.05이며 cache 효율과 overdraw의 교환을 제어함. 유효하지 않은 mesh·LOD·옵션은 `std::invalid_argument`를 던지고 할당 실패는 표준 예외를 따름. GPU context 없이 서로 독립적인 입력을 각 스레드에서 처리할 수 있음.

`AnalyzeMeshLocality(mesh, overdraw=false)`는 소프트웨어 모델을 반환함. `Acmr`는 triangle당 정점 변환 횟수, `Atvr`는 참조 정점당 변환 횟수, `Overfetch`는 필요한 vertex bytes 대비 fetch bytes임. cache 모델은 FIFO 16·warp 32, fetch 모델은 64-byte cache line·128 KiB cache를 사용함. `HasOverdraw=true`인 경우에만 software raster의 `PixelsCovered / PixelsShaded / Overdraw`가 유효함. index 수는 analyzer의 32-bit counter 보호를 위해 `UINT32_MAX/256` 이하임. 기존 `CacheMissesBefore/After`는 별도의 단순 16-entry LRU 모델임. 이 수치들은 실제 GPU counter·시간·FPS가 아니며 hardware별 효과는 실제 장면에서 측정함.

Renderer는 위 cache/fetch 최적화를 사용하고, 전체 vertex 수가 Native는 65,536 이하, WebGL2는 65,535 이하이면 base/LOD GPU index를 16비트로 저장함. WebGL2의 0xffff는 [primitive restart 예약값](https://registry.khronos.org/webgl/specs/latest/2.0/#NO_PRIMITIVE_RESTART_FIXED_INDEX)이므로 그보다 큰 population에는 32비트를 사용함. CPU `MeshData`의 32비트 index 계약은 유지함. overdraw 재정렬은 CPU 최적화 API에서 명시적으로 선택할 수 있으며 내장 Renderer는 자동 적용하지 않음. Renderer에 메시를 전달하면 자체 cache/fetch pass를 수행하므로 사전에 만든 triangle 순서를 보존하는 계약은 아님. 정적 instancing은 같은 변환 목록의 GPU buffer를 재사용하며 목록이 바뀌면 교체함. 소프트웨어 분석·정점 순서 최적화는 [meshoptimizer](https://github.com/zeux/meshoptimizer/tree/v1.3)의 모델과 알고리즘을 사용함.

```cpp
#include <minvex/Optimization.h>
lv::MeshOptimizationOptions options;
options.Overdraw = true; // 애플리케이션이 불투명 정적 메시임을 확인한 경우
auto optimized = lv::OptimizeMesh(mesh, lods, options);
auto locality = lv::AnalyzeMeshLocality(optimized.Geometry);
```

## 사용 예제

### Standalone Viewer

```cpp
#include <minvex/Viewer.h>
#include <cstdio>

int main() {
    lv::Viewer viewer;
    auto object = viewer.AddModel("model.glb");
    if (!object) {
        std::fprintf(stderr, "%s\n", object.Error().Message.c_str());
        return 1;
    }
    return viewer.Run() ? 0 : 1;
}
```

기본값은 1280×720, VSync·기본 입력·자동 Focus 활성화 및 `MakeDefaultQualityProfile()`입니다. `ViewerRunOptions::OnFrame`에서 Scene을 갱신할 수 있으며 `PlayAnimation()`으로 재생 중인 애니메이션은 기본적으로 callback 전에 진행합니다. 직접 진행하려면 `AdvanceAnimations=false`로 설정하고 `Scene::UpdateAnimations()`를 한 번 호출합니다. `ViewerFrameInfo::DeltaTimeSeconds`는 업데이트 사이의 경과 시간을 최대 0.25초로 제한한 값입니다. 이동 속도가 초당 단위라면 이 값을 곱해 프레임별 변위를 구합니다.

`MakeDefaultQualityProfile()`은 Viewer·EmbeddedRenderer·Editor의 시작 품질이며 Medium을 바탕으로 PBR·PCF 그림자·2× MSAA·FXAA·4× 비등방성 필터·비압축 텍스처를 요청합니다. 기본 프로파일은 장치 대체를 허용하며 `GetQuality()`에서 요청값, 적용값과 조정 사유를 확인할 수 있습니다. `MakeQualityProfile()`로 Low·Medium·High를 선택하면 해당 프리셋의 설정을 사용합니다.

### 렌더링 안티앨리어싱

`QualityOverrides::MsaaSamples`는 삼각형의 경계 피복을 1·2·4·8개 표본으로 렌더링합니다. `QualityOverrides::Fxaa`는 최종 장면의 대비가 높은 경계를 감지해 부드럽게 처리합니다. HDR과 독립적으로 적용되며 보통 UI 합성 전에 실행됩니다. 이전 품질 파일은 HDR 설정에서 FXAA 여부를 상속합니다.

상대 해상도의 `ResolutionScale`은 0.5–2입니다. 1보다 큰 값은 `MaxRenderHeight`와 장치 한도 내에서 출력보다 높은 해상도로 장면을 렌더링한 뒤 뷰포트에 맞춰 축소합니다. 1920×1080에서 정확한 2×를 요청하려면 `MaxRenderHeight`를 2160 이상으로 설정합니다. 해상도 두 축을 각각 두 배로 키우면 장면 픽셀이 네 배가 됩니다. MSAA·FXAA·슈퍼샘플링은 함께 사용할 수 있으며 `RenderTargetBytes()`가 버퍼 비용을 반영합니다.

**접촉 음영(SSAO)**  원근·직교 카메라의 Lit 화면에서 물체가 맞닿은 자리를 어둡게 합니다. 가까운 깊이 차이만 반영하므로 화면 밖의 물체나 깊이를 기록하지 않는 투명 표면은 차폐물로 반영되지 않습니다. 깊이에 따라 최종 장면 색에 적용되며 재질의 차폐 텍스처와 함께 쓸 수 있습니다. 깊이를 기록하지 않은 빈 배경과 나중에 합성하는 UI는 그대로 유지합니다. 정밀한 색 비교에는 끄는 편이 좋습니다.

```cpp
auto quality = lv::MakeQualityProfile(lv::QualityPreset::High);
quality.Overrides.Ssao = true;
quality.AllowFallback = true;
lv::ViewerOptions options;
options.Quality = quality;
lv::Viewer viewer(options);
```

기본 프리셋은 꺼져 있고, QuickStart의 `studio::Options()`는 켜도록 요청합니다. Editor에서는 **Contact shading (SSAO)**로 설정합니다. Python에서는 `ssao`를 사용합니다. 깊이 읽기에는 `QualityCapabilities::DepthSampling`이 필요하며 MSAA가 켜져 있으면 `MsaaDepthSampling`도 필요합니다. WebGL 2에서는 사용할 수 없습니다. `AllowFallback`을 허용하면 미지원 환경에서 끄고 조정 내용을 보고합니다. 미허용 시 `UnsupportedFeature`를 반환합니다. 메모리 한도를 초과하면 `InsufficientResource`를 반환하거나 허용한 대체 설정을 적용합니다.

색 출력은 FXAA·HDR과 공유하고 깊이 텍스처는 피사계 심도 효과와 공유합니다. 깊이 저장 비용은 `4 × ceil(너비 / 2) × ceil(높이 / 2)`바이트입니다. 별도 후처리 출력이 없었다면 픽셀당 4바이트도 필요합니다. `RenderTargetBytes()`에 포함됩니다. 진단 뷰에서는 SSAO를 생략합니다.

태양광의 PCF는 텍셀 안의 위치에 따라 3×3 비교의 가중치를 조정합니다. 반사광이 좁게 모이는 PBR 표면에서는 기하 법선이 한 픽셀 안에서 크게 변할수록 반사 영역을 넓혀 작은 하이라이트의 깜빡임을 줄입니다.

[Quality.h](../include/minvex/Quality.h)의 품질 파일은 v1–v4를 읽습니다. `fxaa`를 명시하거나 렌더 배율이 100%를 초과하면 v3, `ssao`를 명시하면 켜짐·꺼짐 모두 v4로 저장합니다. v3 이하의 파일은 SSAO를 끈 상태로 엽니다.

### Quick Start 실행

초기 실행용 `minvex_quickstart`는 모델 경로를 생략하면 아날로그 카메라를 조립한 상태로 엽니다. `Space`로 회전을 멈추거나 다시 시작하고 `E`로 분해·재조립, `C`로 색상 변경, `R`로 초기화합니다. GLB·glTF·OBJ·FBX 경로를 첫 인자로 주면 `Viewer::AddModel()`로 외부 모델을 엽니다. 명령 끝에 `--frames N`을 붙여 자동 종료할 수 있습니다. [소스](../examples/QuickStart/Main.cpp) · [빌드 명령](#설치-sdk로-첫-장면-빌드) · [다른 예제](#작업별-예제-찾기)

`minvex_quickstart_procedural`은 부모 관절의 회전에 따라 집게와 화물의 위치를 갱신합니다. 좌우 방향키로 어깨의 목표각을 한 번에 0.45 rad씩 조절하며 범위는 ±1.35 rad입니다. 버튼에 포커스가 없을 때는 `Space`·`Shift+Space`도 사용할 수 있습니다. `G` 또는 **Transfer**로 두 지그 사이에서 화물을 옮기며, 3.2초의 이송 중에는 수동 회전 입력을 무시합니다. `Home`으로 카메라를 복원합니다. [로봇 동작 코드](../examples/QuickStart/ProceduralScene.h) · [물리 기반 로봇](#로봇팔-작업-셀-시뮬레이션)

`minvex_quickstart_skinning`은 관절에 따라 주름 호스가 휘는 모습을 보여 줍니다. `Space`로 재생·일시정지, `Shift+Space`로 정지, `W`로 가중치 표시를 전환합니다. `0`·`1`·`2`를 누르면 0°·45°·90°에서 각각 멈춥니다. [본과 클립 설정](#파일-없이-스켈레탈-메시-만들기)

#### 후디와 와이드진 Quick Start

`minvex_wardrobe`는 두 인체를 생성하고 카탈로그 원본 후디와 와이드진을 맞춰 입힙니다. **Cloth**와 3/4 카메라로 시작합니다. 로컬 팩의 **Run**은 `Slow Run`, **Sit**은 `Stand To Sit`을 재생합니다. **Layer collision**을 양방향이나 단방향으로 전환하면 같은 시점까지 재시뮬레이션합니다. **Show pins**는 천의 고정점을, **Show pose weights**는 스키닝 정점의 가장 큰 관절 가중치를 표시합니다. [착장 소스](../examples/QuickStart/Wardrobe.cpp)

**Inspect contact**는 현재 시점을 멈추고 후디·진 순서의 인체 최대 관통 깊이와 옷끼리 교차한 삼각형 쌍의 개수를 보여 줍니다. `--inspect-motion run` 또는 `--inspect-motion sit`은 동작에서 12자세를 샘플링해 같은 수치를 출력합니다. `--benchmark run`과 `--benchmark sit`은 동작 뒤에 `street`(기본값), `sport`, `dress` 중 하나를 받습니다. 예를 들어 `--benchmark sit sport`는 운동복을 입은 두 인체의 상하의 네 벌을 계산합니다. 신발과 소품은 성능 측정에서 제외됩니다. 두 인체 모두 선택한 동작의 클립이 있어야 하며, 없으면 측정을 중단합니다. Low·1280×720, 목표 60 FPS, 기본 정밀 보정으로 프레임마다 1/60초씩 진행합니다. 30프레임 예열 후 120개의 프레임 간격과 천 갱신 시간의 p95, 1/30초 초과 횟수, 자세·천·렌더 제출의 평균 CPU 시간을 출력합니다. 프레임 간격은 새 장면을 그리는 콜백 사이의 시간입니다. 명령 끝에 `--bodies left.glb right.glb`를 추가하면 가져온 인체를 사용합니다.

`minvex_wardrobe --showcase [--bodies left.glb right.glb]`는 왼쪽 남성과 오른쪽 여성 인체의 캐주얼·스포츠·외출복을 비교합니다. 스포츠 착장으로 시작해 두 인체가 함께 걷고 착장이 자동으로 바뀝니다. 착장을 직접 선택하면 자동 전환이 꺼집니다. 걷기·달리기·앉기, 정면·사선·옆면, 일시정지와 1/60초 전진을 선택할 수 있습니다. **관통 확인**은 재생을 멈추고 착용자별 상의·하의에서 인체와의 최대 관통 깊이를 mm로 표시합니다.

`minvex_wardrobe_capture`는 작업 디렉터리에 정면과 측면 PPM을 저장합니다. `--compare`는 고정된 3/4 카메라에서 기준 재단·스키닝·천 물리를 각각 저장합니다. `--catalog`와 `--catalog-t`는 기본 제공 의상 23종의 팔을 내린 모습과 T포즈를 각각 저장하고 관통 검사 결과를 출력합니다. `--catalog-flex`는 팔꿈치를 굽힌 상의를, `--heels`는 하이힐 장면과 발바닥·깔창 사이의 부호 있는 간격을 저장·출력합니다. 각 모드 뒤에 외부 인체 두 개의 경로를 전달할 수 있으며, `--outfit`은 착장 장면 파일도 저장합니다. 정면·측면 PNG는 로컬 **Slow Run** 클립의 첫 자세에 천을 정착시킨 뒤 선형 RGB를 표시용 sRGB로 변환한 결과입니다. 요청한 이름의 클립이 없으면 첫 번째 클립을 사용하고, 클립이 하나도 없으면 기본 자세로 캡처합니다. [정면 기준](../examples/QuickStart/reference/wardrobe-front.png) · [측면 기준](../examples/QuickStart/reference/wardrobe-side.png)

#### GLB 정비 매뉴얼 Quick Start

`minvex_maintenance <assembly.glb> [--replacement <variant.glb>]`는 강체 모델 한 개를 절차의 부품 단위로 나눠 표시합니다. 설치 SDK에는 샘플 `MaintenanceGearbox.glb`와 같은 ID를 다른 노드 순서로 구성한 `MaintenanceGearboxAlt.glb`가 포함됩니다. 두 경로와 `--exercise`를 전달하면 Viewer에서 정·역순 전환, 이동 중 역전, 연속 입력, 모델 교체를 자동으로 재현하고 종료합니다.

[보조 예제 빌드](#보조-예제-빌드)에서 `minvex_maintenance`를 빌드한 뒤 SDK 루트에서 아래처럼 실행합니다. **이전**, **다음**으로 분해·조립 단계를 이동하고 **모델 교체**로 GLB를 바꿉니다. 모델 영역은 드래그로 회전하고 휠로 확대·축소하며 안내 패널에서 휠을 돌리면 부품 목록이 스크롤됩니다.

```powershell
$assets = "./share/minvex/examples/assets"
./build/windows-release-examples/minvex_maintenance.exe "$assets/MaintenanceGearbox.glb" --replacement "$assets/MaintenanceGearboxAlt.glb"
```

- **부품 ID.** GLB의 렌더링 노드 이름을 애플리케이션의 지속 ID로 사용합니다. 샘플은 `housing`, `cover`, `drive_gear`, `driven_gear`, `bolt_fl`, `bolt_fr`, `bolt_bl`, `bolt_br`를 각각 한 번 요구합니다. 부모 그룹의 이름은 자유입니다. 노드 순서와 메시 이름은 바꿀 수 있습니다. 입력의 누락·중복·추가 렌더링 노드나 강체 계약 위반은 로드 오류로 처리합니다. 부모 변환이 포함된 `ModelPart::Transform`은 TRS로 분해 가능해야 합니다. 자체 제품의 부품 구성이나 좌표계가 다르면 ID 목록, 단계별 상태, 이동 방향과 거리를 제품에 맞춰 정의합니다. [부품 매핑 소스](../examples/QuickStart/MaintenanceModel.h)
- **Scene 연결.** 실행할 때 ID를 `Scene::AddModel()`로 받은 `ObjectId`에 연결합니다. 같은 GLB 메시를 쓰는 노드는 하나의 불변 `ModelHandle`을 공유하며, 이동·숨김·재질 강조는 각 `ObjectId`에 적용합니다. 모델 교체는 새 후보의 모든 부품을 검사한 뒤 `Scene::SetModel()`로 기존 객체에 연결합니다. 같은 단계의 위치·가시성·재질을 새 모델에 다시 적용하고 카메라를 유지합니다.
- **단계 전환.** `UiCanvas::PollActivations()`를 순서대로 읽어 새 목표 단계를 정합니다. 새 움직임은 마지막으로 Scene에 적용한 위치에서 시작해 `ViewerFrameInfo::DeltaTimeSeconds`로 진행합니다. 단계 종료 위치는 GLB 조립 자세를 기준으로 계산하고, 분리된 부품은 목표 위치에 도달할 때 숨깁니다. 이전 단계로 돌아가면 그 위치에서 부품을 다시 표시합니다. [단계 전환 소스](../examples/QuickStart/Maintenance.cpp)
- **한글 레이아웃.** 논리 창 크기를 기준으로 패널 너비와 안내 글자 크기를 조절합니다. 안내문은 `WidthSizing=Fill`과 `HeightSizing=Hug`로 줄 수가 달라질 때 높이를 다시 계산합니다. 샘플은 U+2060 WORD JOINER로 어절 내부의 줄바꿈을 억제하고 공백에서 줄을 나눕니다. 글자 크기와 최소 패널 너비는 가장 긴 어절이 들어가도록 선택합니다. 설명과 부품 목록은 세로 스크롤 영역에 두고 단계 버튼은 패널 하단에 둡니다. [UI 소스](../examples/QuickStart/Maintenance.cpp)

### Viewer 실행 검사

`ViewerRunOptions::FrameLimit`을 지정하면 자동 종료할 수 있습니다. `Run()` 성공 뒤 `GetTelemetry()`에서 종료 시점의 스냅샷을 읽습니다. 품질·디버그 설정을 유지하는 짧은 검사에서는 `Frames.TotalRenderedFrames`로 집계된 렌더 프레임 수를 확인할 수 있습니다.

`Frames.DrawCalls`와 `Frames.Triangles`는 최근 프레임의 제출 통계이며, 해당 프레임에서 수행된 그림자·후처리·UI 작업도 포함합니다. 장면의 일반 삼각형 제출 수는 같은 스냅샷의 `Optimization.SubmittedTriangles`에서 확인합니다. 활성 그래픽 세션에서 장면 패스를 조사하려면 `GetRenderDebugInfo()`의 `Passes`에서 `Scene`을 찾습니다. `OnFrame`은 다음 제출 전에 실행되므로 이 콜백에서 조회하는 진단은 이전 제출까지 반영합니다. 인스턴싱을 사용하면 여러 객체를 한 번의 draw call로 제출할 수 있습니다.

`GetRenderDebugInfo().Value().Ui`는 마지막 제출 프레임의 UI 합성 여부, 캔버스 리비전, 비트맵 갱신 여부, 래스터화와 업로드 준비·제출의 CPU 밀리초, 행 패딩을 포함한 전송 바이트를 반환합니다. 렌더러의 비트맵과 CPU 캐시의 리비전이 일치하면 변경된 영역만 래스터화하고 전송합니다. `BitmapUpdated`는 실제 픽셀 업로드가 있을 때 참입니다. 캔버스 리비전과 크기·배율이 그대로면 기존 비트맵으로 합성하고 래스터화·전송 비용은 0입니다. On-Demand가 프레임을 생략하면 마지막 제출의 스냅샷을 유지합니다.

고정 크기 또는 Fill 위젯의 `SetRuntimeText`는 배치를 재계산하지 않습니다. 글리프 캐시를 사용할 수 있고 위젯의 배치와 장식이 같으면 이전·새 글리프가 차지한 영역을 다시 합성합니다. 동일 영역에 겹친 위젯과 클리핑도 적용됩니다. Hug 크기, 배율, 해상도 또는 장식이 바뀌면 해당 변경 범위에 맞춰 다시 계산합니다. 캐시 한도는 32 MiB입니다.

### Standalone Viewer GPU 풀

`ViewerOptions::GpuPools`에서 전체 그래픽 세션의 Buffer, Image, Sampler, Shader, Pipeline, View 슬롯을 Viewer 생성 전에 지정할 수 있습니다. 각 값은 0 또는 1–65535입니다. 0은 네이티브 기본값이며 리소스별 기본 슬롯 수는 순서대로 128, 128, 64, 32, 64, 256입니다. 범위를 벗어난 값에는 `Run()`이 창 생성 전에 `InvalidArgument`를 반환합니다.

```cpp
#include <minvex/Viewer.h>

lv::ViewerOptions options;
options.GpuPools.Buffers = 512;
options.GpuPools.Pipelines = 96;
lv::Viewer viewer(options);
```

메시 프리미티브는 동일한 셰이더와 렌더 상태의 파이프라인을 공유합니다. 품질 변경 중에는 기존 장면과 후보 장면의 지오메트리·텍스처가 함께 메모리에 올라갈 수 있습니다. 풀 한도에 도달하면 `SetQuality()`는 `InsufficientResource`를 반환하고 기존 품질을 유지합니다. 슬롯 수와 GPU 바이트 사용량은 각각 별도 지표입니다. [Viewer.h](../include/minvex/Viewer.h)

활성 Viewer 또는 Embedded 세션이 소유한 스레드에서 `GetRenderDebugInfo().Value().GpuPools`를 조회하면 여섯 풀의 현재 점유 슬롯, 세션 최대 점유 슬롯, 용량을 확인할 수 있습니다. Editor의 **Render Debugger → GPU pool slots**에는 Editor UI가 같은 세션에서 사용한 슬롯도 포함됩니다. 최대값은 그래픽 세션을 새로 초기화할 때 재설정합니다.

`DebugOptions::InspectInstancing = true`를 적용하면 `RenderDebugInfo::Instancing`에 마지막 제출의 컬러 패스 기준 객체별 프리미티브 수가 결과별로 표시됩니다. `InstancingOutcome`은 배치됨, 재질 오버라이드, 포즈·스킨·Morph, 블렌딩, 절두체 제외, 같은 메시·LOD·와인딩을 가진 다른 배치 후보 없음 등을 구분합니다. Editor에서는 **Inspect instancing**을 켜고 **Object instancing**을 펼칩니다. [Debug.h](../include/minvex/Debug.h)

### Standalone·Embedded·Editor 사이의 장면 교환

`minvex_scene_handoff`는 모델을 비동기로 가져와 사용자 키를 부여하고 같은 장면을 여러 호스트에서 다시 엽니다. `create MODEL DIRECTORY`는 장면과 UI를 저장하고, `view DIRECTORY_OR_SCENE [FRAMES]`와 `capture DIRECTORY_OR_SCENE OUTPUT.ppm`은 디렉터리 또는 장면 경로를 받습니다. 디렉터리를 지정하면 UI와 이벤트도 연결합니다. Windows 소스 루트에서 실행하는 예입니다.

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target minvex_scene_handoff minvex_editor
$bin = './out/build/windows-release/bin'
& "$bin/minvex_scene_handoff.exe" create './examples/assets/SharedBox.glb' './out/handoff'
& "$bin/minvex_scene_handoff.exe" view './out/handoff'
& "$bin/minvex_scene_handoff.exe" capture './out/handoff' './out/handoff/embedded.ppm'
& "$bin/minvex_editor.exe" './out/handoff/recovery.mvxscene.json' --ui './out/handoff/screen.mvxui.json'
```

Editor의 **Window → UI Designer**에서 레이아웃이나 스타일을 바꾸고 **Save UI**를 누릅니다. `sensor.reading`과 `sensor.toggle` 키를 유지하면 Viewer에서 센서 값 표시와 버튼 동작이 다시 연결됩니다.

`Viewer::OpenScene(path)`는 호출 스레드에서 장면과 외부 에셋을 검증한 뒤 Viewer의 Scene과 에셋 레지스트리를 함께 교체합니다. 성공하면 저장된 카메라를 사용하고 진행 중인 이전 비동기 가져오기·Hot Reload 작업을 취소합니다. Hot Reload가 켜져 있으면 새 장면의 파일 참조를 감시합니다. 객체 ID는 재할당되므로 `FindObjectByUserKey`로 다시 찾습니다. 파일 기반 모델 인스턴스에는 `Viewer::ReimportModel`을 바로 호출할 수 있으며 같은 에셋을 공유하는 인스턴스에 함께 적용됩니다. 실패하면 기존 장면과 에셋을 유지합니다. `Viewer::SaveScene(path)`는 현재 장면과 열었던 에셋 라이브러리를 SceneIO 형식으로 저장합니다.

Standalone은 Viewer가 에셋 레지스트리를 소유합니다. Embedded 앱은 자신의 `AssetRegistry`로 `LoadScene`을 호출하고 반환된 `SceneArchive::World`를 렌더러에 전달합니다. Editor 앱은 `EditorDocument::Open/Save`로 같은 장면의 에셋 라이브러리와 편집 상태를 관리합니다. UI는 별도 `.mvxui.json` 파일이며 `UiCanvas::Load` 후 키를 조회하고 `SetRuntimeText`와 `PollActivations`에 현재 ID를 사용합니다. Editor에서 `--ui`로 문서를 함께 열거나 UI Designer에서 열 수 있습니다. [장면 교환 Quick Start](../examples/QuickStart/SceneHandoff.cpp)

### 파일 없이 스켈레탈 메시 만들기

[SkinningScene.h](../examples/QuickStart/SkinningScene.h)의 `skinning::AddArm(scene)`은 두 본에 연결된 주름 호스를 만듭니다. `skinning::Build(scene)`은 여기에 조명과 고정 지그를 추가합니다. 양 끝의 플러그는 각각 하나의 본에 고정하고, 유연한 구간에서는 X축 위치로 계산한 비율 `t`에 `t²(3−2t)`를 적용해 두 번째 본의 가중치를 구합니다. Scene에 추가하기 전에 `ValidateModel()`로 메시·노드·스킨·클립의 참조와 한도를 확인합니다. [단면과 재질](../examples/QuickStart/FlexCoupling.h)

| 데이터 | 두 본 예제의 값과 계약 |
|---|---|
| 노드와 스켈레톤 | `ModelAsset::Nodes`와 `SkeletonAsset::Joints`의 인덱스와 부모가 일치합니다. 노드 0은 메시, 노드 1은 위팔 본, 노드 2는 팔꿈치 본입니다. 회전 트랙은 팔꿈치의 노드 ID인 2를 사용합니다. |
| 정점의 본과 가중치 | `Vertex::Joints`의 값은 `SkinAsset::Joints`의 슬롯을 가리킵니다. 예제의 팔레트는 `{1, 2}`입니다. 팔꿈치 중앙의 정점은 슬롯 0·1에 각각 0.5의 가중치를 둡니다. 정점당 최대 4개 슬롯의 가중치 합을 1로 맞추고, 사용하지 않는 슬롯에도 범위 내 인덱스를 둡니다. |
| 역바인드 행렬 | 예제 정점은 모델 공간에 있습니다. 각 슬롯에는 해당 본의 모델 공간 바인드 행렬을 역행렬로 넣습니다. 팔꿈치의 바인드 행렬은 X축으로 1만큼 이동하므로 역바인드는 X축으로 −1만큼 이동합니다. 렌더러는 현재 본의 모델 공간 행렬과 역바인드를 곱해 정점에 적용합니다. |
| 메시 연결과 재생 | 메시 프리미티브에 `HasSkinning`을 설정하고 렌더링하는 `ModelPart`에 메시 노드와 스킨 인덱스를 지정합니다. `PlayAnimation(arm, 0)`은 첫 클립을 재생하고 `StopAnimation(arm)`은 재생을 멈춰 클립의 첫 자세로 돌아갑니다. Viewer는 기본 설정에서 경과 시간에 맞춰 애니메이션을 진행합니다. |

`Bend` 클립은 0·1·2초에 각각 0°·90°·0°입니다. 관절 X=1을 기준으로 끝점 (2, 0, 0)은 1초에 (1, 1, 0)으로 이동하고 2초에 처음 위치로 돌아옵니다. `minvex_quickstart_skinning --exercise`는 각도·가중치·재생 조작을 재현합니다.

[캡처 예제](../examples/QuickStart/FrameCapture.cpp)는 `straight.ppm`과 `bent.ppm`을 1280×720으로 저장합니다. 각 정점의 가중치 합과 1의 차이는 0.00001 이하이고, 0·0.5·1·2초의 끝점 위치 오차도 0.00001 이하여야 합니다. 0°·90°의 선형 RGB에서 8비트 채널 하나 이상이 16 이상 달라진 픽셀이 전체의 2% 이상인지, `Stop()` 후 첫 화면이 복원되는지 확인합니다.

같은 형상에 다른 색을 적용하는 객체에는 동일한 `ModelHandle`을 전달합니다. `Scene::GetMaterial()`로 재질을 복사한 뒤 `BaseColor`를 변경하고 `Scene::SetMaterial()`로 인스턴스에 적용합니다. 네이티브 렌더링의 메시 업로드가 GPU 리소스 풀 한도에 도달하면 `ErrorCode::InsufficientResource`와 함께 메시·프리미티브, 리소스 종류, 점유 슬롯 수와 한도가 표시됩니다.

### Animation / Cross-fade

아래 코드는 애플리케이션의 초기화·갱신 함수 안에서 사용함.

```cpp
#include <minvex/Asset.h>

lv::AssetRegistry assets;
auto model = assets.LoadModel("character.glb");
lv::AnimationPlayer player;
player.Bind(model);
if (model->Animations.size() >= 2) {
    player.Play(0);
    player.Update(.5);
    player.CrossFade(1, .3); // Clip 1로 0.3초 동안 전환
    player.Update(.15);
    auto weight = player.BlendWeight(); // 0.5
    auto pose = player.Evaluate();
}
```

`CrossFade(clip, seconds=.3)`는 0초이면 즉시 전환함. 재전환·Paused/Stopped 상태에서는 현재 base pose를 source로 고정함. Position/Scale은 선형 보간, Rotation은 Slerp, 수동 Pose override는 Additive 뒤, IK 앞에 적용함. Scale 부호가 호환되지 않는 조합은 거부함.

Pause·속도 0은 전환도 멈추며 Seek·Play·Stop·ResetPose는 전환을 해제함. `Stop()`은 Clip과 override를 유지하고 time=0, `ResetPose()`는 Clip·override를 해제하여 Reference Pose로 돌아감. `ApplyPose()`·`SetJointOverride()`로 full/partial Pose를 적용하며 speed 기본값은 1, loop는 true임.

### Pose Blending Core

`PoseBuffer`는 SkeletonSignature·노드별 LocalTransforms·Channels를 소유하는 CPU 값 타입임. `PoseChannels`는 None/Translation/Rotation/Scale/All 비트이며 `|`·`&`로 조합함. `ReferencePoseBuffer()`의 채널은 None이고 `EvaluateAnimation()`은 Clip에 기록된 채널만 표시함. 없는 채널은 Reference Pose로 보완하며 읽기 전용 노드는 원본 행렬을 유지함.

```cpp
const auto& skeleton = model->Skeleton; // 유효한 ModelHandle
auto a = lv::EvaluateAnimation(skeleton, model->Animations.at(0), .5);
auto b = lv::EvaluateAnimation(skeleton, model->Animations.at(1), .25);
auto mixed = lv::BlendPoses(skeleton, a, b, .5f);
auto finalPose = lv::ApplyPoseOverrides(skeleton, mixed, player.Overrides());
auto matrices = lv::ComposePose(skeleton, finalPose); // Local/Global 행렬
```

`EvaluateAnimation()`은 유한한 0 이상 시간을 받아 duration까지 clamp함. 재생 상태·loop·Morph weight는 별도임. `BlendPoses()`는 weight [0,1], Translation/Scale Lerp·Rotation shortest-arc Slerp를 사용함. 선택한 Scale의 부호는 양쪽이 같아야 하며 endpoint에도 같은 검사를 적용함. 채널 누락은 weight 재정규화 없이 Reference와 혼합함.

`AnimationInterpolation`은 `Step`·`Linear`·`CubicSpline`임. `CubicSpline` track은 key마다 초당 변화량인 `InTangents`·`OutTangents`를 가지며 glTF `CUBICSPLINE`과 같은 cubic Hermite 곡선으로 평가함. Rotation은 성분별로 보간한 뒤 정규화함. 다른 보간 방식의 track은 두 배열을 비워 둠. 곡선은 key 사이에서 key 값을 넘을 수 있으므로 `ValidateAnimation()`이 구간 전체를 검사하고, 0에 닿는 Scale과 [-100,100]을 벗어나는 Morph weight를 거부함.

`BlendPoses(..., weight, channelMask)`는 노드 수와 같은 `std::span<const PoseChannels>`를 선택적으로 받음. 빈 mask는 전체 채널 선택이며 미선택 채널은 from을 유지함. 결과 채널은 `from | (to & mask)`임. 수동 Pose는 `ApplyPoseOverrides()`로 해당 노드의 전체 TRS를 대체하며 이후 IK가 회전을 조정할 수 있음. `AnimationPlayer::EvaluatePose()`도 같은 evaluator/composer 경로의 최종 local buffer를 반환함.

`ValidatePoseBuffer()`는 실제 Skeleton 서명·정확한 배열 길이·채널 비트·활성 TRS·읽기 전용 노드를 검사함. 누락 채널의 저장 값은 무시함. 불일치·잘못된 시간/weight·비정상 Quaternion/Scale은 `std::invalid_argument`임. 함수는 입력을 수정하거나 보관하지 않으며, immutable 입력을 공유하는 별도 버퍼 평가는 병렬 사용 가능함. Player의 동시 수정/평가는 금지임.

`PoseBuffer`와 채널 마스크는 평가 중에만 쓰며 파일에 저장하지 않습니다. 크로스 페이드의 실시간·고정 소스 처리와 재정의 순서는 유지됩니다. 모프는 별도 채널에서 평가합니다.

### 런타임 두 뼈 IK

재생 중인 캐릭터가 손을 물체에 대거나 발을 바닥에 놓게 하려면 직접 이어진 세 관절을 선택합니다. 아래 함수는 Minvex 인체의 왼팔을 사용합니다. 다른 리그에서는 해당 관절 이름을 바꾸세요. 매 틱 애니메이션을 갱신한 뒤, 의상 시뮬레이션과 렌더링 전에 호출합니다.

```cpp
#include <minvex/Scene.h>
#include <array>

void Reach(lv::Scene& scene, lv::ObjectId wearer, lv::Vec3 worldTarget, lv::Vec3 worldElbowHint) {
    auto& player = scene.GetAnimation(wearer);
    const auto& skeleton = player.Model()->Skeleton;
    const auto toModel = scene.GetWorldTransform(wearer).InverseAffine();
    lv::TwoBoneIKTarget arm;
    arm.Root = lv::FindSkeletonJoint(skeleton, "UpperArm.L");
    arm.Middle = lv::FindSkeletonJoint(skeleton, "Forearm.L");
    arm.Tip = lv::FindSkeletonJoint(skeleton, "Palm.L");
    arm.Target = toModel.TransformPoint(worldTarget);
    arm.Pole = toModel.TransformPoint(worldElbowHint);
    player.SetIKTargets(std::array{arm});
}
```

- `Target`은 끝 관절이 닿을 모델 공간의 점입니다. `Pole`은 팔꿈치나 무릎이 굽을 쪽을 가리키는 선택적 **점**입니다. 생략하거나 목표 축과 일치하면 입력 자세의 굽힘을 따르고, 일직선이면 수직 방향을 선택합니다. 닿지 않는 목표는 뼈 길이를 유지하며 가능한 거리로 제한합니다.
- `Weight`는 0에서 입력 자세, 1에서 전체 보정이며 중간값은 로컬 회전을 보간합니다. 기본값은 1입니다. `PreserveTipRotation`의 기본값은 `true`로 손이나 발의 기존 모델 공간 방향을 유지합니다. `false`이면 끝 관절의 로컬 회전을 유지합니다.
- `SetIKTargets()`는 현재 자세에서 검증한 목록을 복사해 한 번에 교체합니다. 여러 목표는 전달 순서대로 적용하므로 같은 관절을 쓰면 뒤의 목표가 앞의 결과에 영향을 줍니다. `IKTargets()`가 반환하는 뷰는 목록을 변경하거나 플레이어를 파기하기 전까지만 사용하세요. `ClearIKTargets()`나 빈 목록으로 해제합니다. `Bind()`와 `ResetPose()`도 목표를 지우며 호환되는 `Rebind()`는 유지합니다.
- `EvaluatePoseBeforeIK()`로 보정 전 자세에서 목표를 구하면 직전 IK가 다음 계산에 섞이지 않습니다. `EvaluatePose()`·`Evaluate()`·`CapturePose()`와 Leader Pose 의상은 보정 결과를 사용합니다. 목표는 플레이어별 런타임 상태로 Scene에 저장되지 않습니다. 자세를 캡처하면 그 시점의 회전이 포함됩니다. 같은 플레이어를 동시에 수정하고 평가하지 마세요.
- `lv::SolveTwoBoneIK(skeleton, pose, targets)`는 입력을 변경하지 않고 새 `PoseBuffer`를 반환합니다. 세 관절은 편집 가능한 직접 부모·자식 관계여야 합니다. 두 뼈는 길이가 있어야 하며 첫 두 관절의 로컬 스케일은 양의 균일 스케일이어야 합니다. 잘못된 체인, 유한하지 않은 좌표, 범위 밖 가중치, 퇴화한 자세는 설정 또는 평가 시 `std::invalid_argument`로 거부됩니다. 설정 실패 시 기존 목록을 유지합니다.

[착장 예제](../examples/QuickStart/WardrobeScene.h)는 양쪽 허벅지가 올라오고 손이 무릎에 가까워지면 손을 얹습니다. [LapContact](../examples/QuickStart/LapContact.h)는 모델의 +Y를 위로 보고 손 피부를 다리와 하의 삼각형에 수직 투영합니다. 맨살에는 0.3mm, 천에는 1.5mm의 여유를 둡니다.

`Scene::UpdateClothWithArmIK`는 하의의 현재 표면을 먼저 게시하고, 읽기 전용 콜백에서 팔 IK 목표를 받은 뒤 상의를 갱신합니다. 콜백은 착용자의 `UpperArm`, `Forearm`, `Palm` 체인에 모델 공간 목표를 제공합니다. 이 경로는 독립적으로 포즈를 평가하는 착용자와 전신 IK를 끈 상태에서 사용합니다. 상의가 충돌을 풀 때는 손이 기준으로 사용한 하의 표면을 고정합니다. [의상 피팅 예제](../examples/QuickStart/WardrobeFitting.cpp)는 이 갱신 순서를 앉기와 일시정지 중 하의 교체에 사용합니다.

### 전신 충돌 회피 IK

Minvex 인체에서는 한 번 설정하면 자세를 평가할 때마다 머리, 몸통, 양팔과 손, 양다리와 발의 겹침을 찾아 관절 회전으로 줄입니다. 예제의 상자와 구는 캐릭터 모델 좌표입니다. 월드에 고정된 장애물은 캐릭터가 움직이면 월드 변환의 역행렬로 옮겨 다시 등록하세요. [의자 예제](../examples/QuickStart/SeatedAgent.cpp)는 변환한 여덟 모서리를 감싸는 축 정렬 상자를 사용합니다.

```cpp
#include <minvex/Scene.h>

void AvoidObstacles(lv::Scene& scene, lv::ObjectId body, lv::Bounds seat, lv::Vec3 ball) {
    auto& player = scene.GetAnimation(body);
    auto rig = lv::MakeHumanoidIK(player.Model()->Skeleton);
    rig.Boxes.push_back(seat);
    rig.Obstacles.push_back({ball, ball, 0.12f});
    player.SetFullBodyIK(rig);
}
```

- `MakeHumanoidIK(skeleton)`는 Minvex 관절 이름과 기준 자세의 길이로 캡슐 16개를 만듭니다. 다른 골격에서는 `FullBodyIK::Segments`에 `IKBodySegment{Start, End, ChainRoot, Radius, Mobility, Group, Mask}`를 추가하세요. `ChainRoot`에서 `Start`를 거쳐 `End`로 내려가는 계층이어야 합니다. 두 끝이 같은 관절이면 구입니다. `Start`부터 `ChainRoot`까지 편집 가능한 관절의 회전을 사용하며 회전할 관절의 부모 좌표계에는 양의 균일 스케일이 필요합니다.
- `Mobility`는 0~1의 상대 가중치입니다. 0인 구간에서는 회전을 요청하지 않으며 다른 구간이 공유 관절을 움직일 수 있습니다. 자기 충돌은 `SelfCollision`이 켜져 있고 양쪽의 `Mask & 상대 Group`이 모두 0이 아닐 때 처리합니다. 끝 관절을 공유하는 구간끼리는 검사하지 않습니다. 외부 장애물은 이 필터의 영향을 받지 않습니다.
- 신체 구간은 최대 256개, 외부 캡슐·구 `IKObstacle{Start, End, Radius}`와 `Boxes`는 합계 1,024개까지입니다. 반지름은 양수, `Clearance`는 0 이상이며 기본 0.001입니다. `Iterations`는 1~32, 기본 6입니다. 단위는 모델 좌표와 같고 모든 값은 유한해야 합니다. 유효하지 않은 계층·범위는 `std::invalid_argument`로 거부합니다.
- 플레이어는 애니메이션과 오버라이드, 두 뼈 목표, 전신 충돌 회피 순으로 평가합니다. 충돌을 피하면서 손·발이 목표에서 벗어날 수 있습니다. `SetFullBodyIK()`는 검사한 설정을 복사하며 실패하면 이전 설정을 유지합니다. `GetFullBodyIK()`의 포인터는 미설정 시 널이며 다음 설정 변경 또는 플레이어 파기 전까지 유효합니다. `ClearFullBodyIK()`, `ResetPose()`, `Bind()`는 해제하고 호환되는 `Rebind()`는 유지합니다. 플레이어별 런타임 설정은 Scene에 저장되지 않습니다. 같은 플레이어를 동시에 수정하고 평가하지 마세요.
- 독립 계산은 `lv::SolveFullBodyIK(skeleton, pose, rig)`를 사용합니다. 입력은 그대로 두고 `FullBodyIKResult`에 가장 깊은 겹침이 가장 작았던 `Pose`, 여유를 포함한 전후 최대 깊이 `InitialDepth`·`RemainingDepth`, 수행 횟수 `Iterations`를 반환합니다. 루트 위치와 뼈 길이를 유지하는 이산 자세 보정입니다. 연속 충돌 검사나 의상 삼각형 검사를 대신하지 않으며 모든 접촉의 완전 해소를 보장하지 않습니다.

### Blend Tree

`CreateBlendTree(model, BlendTreeDesc)`가 `shared_ptr<const BlendTreeAsset>`을 반환함. 정의·Clip 참조·삼각분할은 공유하고, `AnimationPlayer::Tree()`의 X/Y·Phase는 인스턴스마다 보유함. 정의는 생성 후 수정하지 않으며 Editor 편집은 새 Tree 생성으로 반영함.

```cpp
lv::BlendTreeDesc desc;
desc.Samples = {{0, 0, 0}, {1, 1, 0}}; // Clip index, threshold X, Y
auto tree = lv::CreateBlendTree(*model, desc);
player.PlayBlendTree(tree);
player.SetBlendParameter("Speed", .5f);
player.Update(.016);
auto weights = player.BlendWeights(); // Sample 순서와 같은 배열
```

Blend1D는 X 오름차순·Y=0인 1~64개 sample을 요구하며 인접 두 Clip을 혼합하고 범위 밖은 endpoint로 clamp함. Blend2D는 `Kind=BlendTreeKind::Blend2D`, 서로 다른 ParameterX/Y 이름과 3~64개 sample을 사용함. Delaunay facet 내부는 barycentric weight, 외부는 가장 가까운 convex-hull edge로 clamp함. `Triangles()`는 Editor/debug용 sample index 배열임.

중복·비정상 좌표·퇴화 영역·잘못된 Clip·Scale 부호를 검사함. 2D 좌표는 전체 extent로 정규화하며 점 간 거리 ≤1e-7 또는 facet 면적 기준 cross ≤1e-10인 수치 퇴화를 거부함. 이름은 최대 256 bytes임. `EvaluateBlendWeights()`는 sample별 비음수 weight를 반환하고, `EvaluateBlendTree(model, tree, x, y, phase)`는 독립 CPU PoseBuffer를 반환함. 유효 contributor의 weight를 정규화하고 등록 순서로 Lerp·progressive shortest-arc Slerp를 적용함. 누락 TRS는 Reference, Morph는 Node/Mesh 기본값으로 보완하며 Player의 수동 TRS override는 IK 전에 적용함.

`PlayBlendTree(tree, restart=true)`는 Clip/cross-fade를 해제하고 첫 sample 좌표로 시작함. 같은 handle에 restart=false이면 현재 파라미터·phase를 유지함. 공통 phase [0,1]에서 각 Clip을 `phase × duration`으로 샘플링하고 cycle duration은 현재 weight의 가중 평균임. 길이 0인 Clip은 t=0으로 샘플링하며 전체 cycle이 0이면 정지한 상수 Pose임. 발 접촉 시점의 자동 동기화는 제공하지 않음.

`SetBlendParameter(name, value)`·`SeekBlendTree(phase)`·`BlendTreeDuration()`을 제공함. 파라미터는 유한한 값, phase는 [0,1]임. 파라미터 편집은 phase를 유지하며 Pause·속도·Loop·역재생은 기존 제어를 따름. Stop은 Tree·파라미터를 유지하고 phase=0, ResetPose는 Tree도 해제함. Play는 단일 Clip으로 전환하고 Tree에서 CrossFade하면 현재 base TRS/Morph를 frozen source로 사용함.

`Viewer`와 `EditorDocument`에서는 `PlayBlendTree`, `SetBlendParameter`, `SeekBlendTree`가 `Result`를 반환합니다. 에디터의 **Animation Controls**에서 이름·파라미터·클립·임계값·좌표를 편집하고 적용하거나 재생합니다. 각 가중치와 2D 삼각분할을 확인할 수 있고, 편집은 실행 취소·다시 실행을 지원합니다. Scene v13부터 공유 트리 정의 최대 1,024개와 각 인스턴스의 위상·파라미터·재생 상태를 저장합니다. 다시 가져올 때는 스켈레톤·모프 구조와 모든 참조 클립의 인덱스·이름·스케일 호환성을 확인합니다.

입력이 잘못됐거나 호환되지 않으면 하위 API가 `std::invalid_argument`를 던집니다. 반환된 핸들이 정의의 수명을 유지합니다. 플레이어나 장면을 편집한 뒤에는 `Tree()` 참조를 다시 얻으세요. 변경할 수 없는 정의를 동시에 읽거나 서로 다른 플레이어를 사용할 수 있습니다. 같은 플레이어의 수정과 평가는 한 번에 하나씩 수행하세요.

### Additive Animation

`AdditivePose`는 SkeletonSignature·LocalDeltas·유효 Channels를 소유함. `MakeAdditivePose(skeleton, sample, reference)`는 Translation 차이, `reference⁻¹ × sample` local Rotation delta, Scale 비율을 생성함. 샘플에 없는 채널은 neutral delta이고 기준에 없는 채널은 Skeleton Reference 값을 사용함.

```cpp
player.PlayBlendTree(tree); // 단일 Clip 또는 Reference base도 가능함
player.SetAdditiveAnimation(clip, .4f); // 기본 기준은 Skeleton Reference Pose임
player.SetAdditiveMask(jointWeights); // 비어 있거나 노드 수와 같은 [0,1] 배열임
player.SeekAdditive(.5);
auto delta = player.EvaluateAdditive();
auto finalPose = player.EvaluatePose();
```

`ApplyAdditivePose(skeleton, base, delta, weight, mask={})`는 weight×Joint mask로 Translation을 더하고, `baseRotation × Slerp(identity, delta, w)`와 `baseScale × Lerp(1, ratio, w)`를 적용함. weight/mask는 유한한 [0,1]이며 0은 base를 유지함. 기준 Scale 절댓값은 1e-8 이상이고 sample과 부호가 같아야 함. 비정상 Quaternion·배열·서명·비율은 `ValidateAdditivePose()` 또는 합성 API에서 `std::invalid_argument`임.

Player는 TRS Additive 레이어 1개를 보유함. `SetAdditiveAnimation(clip, weight, reference={}, mask={})`의 명시적 full/partial PoseAsset은 고정 snapshot이며 빈 기본 인수는 Skeleton Reference임. TRS 채널이 없는 Clip은 거부하고 Morph weight는 기존 base/Tree 평가를 유지함. 순서는 Clip/Cross-fade/Tree → Additive → 수동 Pose override → IK임. `EvaluateBasePose()`·`EvaluateAdditive()`·`EvaluatePose()`로 각 단계를 비교할 수 있음.

`Additive()`의 상태는 Clip·Time·Speed·Loop·Weight·State·Reference·JointMask임. 레이어 속도는 Player 속도와 곱해지고 playhead/loop는 base와 독립임. `RestoreAdditiveAnimation(state)`로 전체 설정을 검증·교체하며 `SetAdditiveWeight/SetAdditiveMask/SeekAdditive()`로 개별 편집함. Seek는 duration까지 clamp함. Pause/Resume은 base와 레이어를 함께 제어하고 Stop은 두 시간을 0으로 되돌리며 설정은 유지함. Play/PlayBlendTree/CrossFade는 레이어를 유지하고 ResetPose는 해제함. `ClearAdditiveAnimation()`은 base를 유지하며 레이어만 제거함.

`Viewer`와 `EditorDocument`의 제어 함수는 `Result`를 반환합니다. 에디터에서는 클립과 기준 자세(스켈레톤·현재 기본 자세·클립 샘플), 가중치·시간·속도·반복, 관절·하위 트리 마스크를 편집하고 **Base / Delta / Final**을 비교합니다. 편집은 실행 취소·다시 실행을 지원합니다. Scene v13부터 레이어의 기준 자세·마스크·재생 상태를 저장합니다. 다시 가져올 때는 스켈레톤, 레이어 클립의 인덱스·이름·시간, 기준 자세와 스케일의 호환성을 검사합니다. Pose v1에는 최종 TRS만 저장합니다.

공유 모델과 클립은 그대로 두고 각 플레이어가 레이어·기준 자세·마스크를 소유합니다. 플레이어나 장면을 편집한 뒤에는 상태 참조를 다시 얻으세요. 같은 플레이어를 동시에 수정하거나 평가하면 안 됩니다. 가중치가 0이거나 마스크가 모두 0인 레이어는 시간이 지나도 정지한 기본 자세의 요청 시 렌더링 결과를 무효화하지 않습니다.

### Animation Event

`AnimationEvent`는 TimeSeconds·Name·Payload이며 `AnimationClip::Events`는 시간순 기본 track임. `SetAnimationEvents(clip, events)`는 공유 Asset을 수정하지 않는 Player별 overlay를 교체함. 빈 overlay는 기본 track을 숨기고 `ResetAnimationEvents(clip)`은 원본을 복원함. `AnimationEvents(clip)`·`EventOverrides()`로 조회함.

```cpp
std::array<lv::AnimationEvent, 1> events{{{.35, "Footstep", "{\"side\":\"L\"}"}}};
player.SetAnimationEvents(clip, events);
player.Play(clip);
player.Update(.4);
auto batch = player.PollAnimationEvents(); // 소유권을 가진 발생 snapshot 배열임
// 또는 player.DispatchAnimationEvents(callback)에서 안전한 시점에 전달함
```

정방향은 `(old, new]`, 역방향은 `[new, old)`임. 같은 시각은 등록 순서를 유지하며 여러 loop도 모두 수집함. loop 경계에서는 정방향 duration→0, 역방향 0→duration 순서로 각각 한 번 발생함. Play·Stop·Pause·Pose 평가·0초 Clip은 자체 이벤트를 발생시키지 않음. Seek/SeekBlendTree는 기본 Silent이며 `AnimationSeekEvents::Collect`를 지정하면 wrapping 없이 이동 구간만 수집함.

Cross-fade는 target Clip만 수집함. Tree는 동일 Clip sample의 weight를 합산해 가장 큰 Clip 하나를 선택하고 동률은 첫 sample 순서임. 주 Clip 변경 시 과거 구간을 재생하지 않으며 Additive Clip은 기본 수집 대상이 아님. 발생값은 Model·Clip index/name·수집 당시 EventIndex·Event snapshot·Reverse를 포함함. index는 편집 이후의 영구 ID가 아니며 loop 반복은 별도 발생임.

Player 큐는 최대 1024개임. 초과 시 `AnimationEventOverflow`를 던지고 해당 Update/Seek의 시간·기존 큐는 유지함. Scene Update는 모든 Player의 이벤트 용량을 먼저 확인함. `PollAnimationEvents()`는 큐를 비워 소유 배열을 반환하고 `PendingAnimationEvents()`는 편집/배출 전까지 유효한 조회 span임. Scene의 batch는 ObjectId를 포함한 `SceneAnimationEvent`이며 객체 순서·Player 내 이동 순서로 반환함.

`DispatchAnimationEvents(callback)`은 큐 snapshot을 먼저 분리하고 모든 callback을 한 번씩 시도함. callback 중 객체 삭제·새 이벤트 수집은 현재 batch를 바꾸지 않음. 실패 시 첫 원예외를 Cause로 가진 `AnimationEventCallbackError`를 마지막에 던짐. Viewer·EditorDocument는 `SetAnimationEvents/ResetAnimationEvents/PollAnimationEvents/DispatchAnimationEvents`와 collecting Seek의 Result Facade를 제공하며 overflow는 InsufficientResource, callback 오류는 CallbackFailure임.

track당 최대 1024개, overlay 최대 256 track, 기본 track별·인스턴스 전체 overlay별 이름/페이로드 합계는 각각 1 MiB임. 이름은 1~256 bytes, payload는 최대 4096 bytes의 NUL 없는 UTF-8이며 시간은 유한한 [0,duration] 오름차순임. 잘못된 데이터는 `std::invalid_argument`임. Player/Scene의 동시 수정·평가는 금지이고 Viewer는 생성한 owner thread에서 사용함. callback은 명시적 Dispatch를 호출한 스레드에서 실행하며 전달된 참조는 해당 호출 동안만 유효함.

에디터의 타임라인에서 마커를 추가·삭제하고 시간·이름·페이로드를 편집합니다. 탐색 중 이벤트 수집 여부를 선택하고 발생 로그를 볼 수 있습니다. 마커 편집은 실행 취소·다시 실행을 지원하며 큐를 비우거나 로그를 확인해도 문서는 변경되지 않습니다. Scene v13부터 이벤트 재정의와 클립 식별 정보를 저장합니다. 발생 큐·콜백·로그는 저장하지 않으며 실행 취소·다시 실행 시 이벤트를 재전송하지 않습니다. 다시 가져올 때는 해당 클립의 식별 정보와 길이를 확인합니다.

### Shared Skeleton / Leader Pose / Socket

공개 정의는 `minvex/Skeleton.h`·`minvex/Scene.h`이며 `minvex::animation`과 `minvex::scene`에 구현됨. 제품명은 Minvex, C++ namespace는 `lv`임.

| API / 타입 | 동작 |
|---|---|
| `SkeletonSocket` | `Name`, 대상 노드 이름 `Joint`, 노드 기준 `LocalTransform` |
| `SharedSkeletonHandle` / `SharedSkeletonAsset` | 불변 Skeleton·공유 소켓 snapshot의 강한 공유 소유권. `Skeleton()`·`Sockets()`로 조회 |
| `CreateSharedSkeleton(skeleton, sockets={})` | 입력을 복사/이동하여 검증한 공유 정의 생성. 본이 하나 이상 필요함 |
| `FindSkeletonJoint(skeleton, name)` | 유일한 노드 이름을 JointId로 해석. 누락·중복 이름 거부 |
| `ValidateSkeletonSocket(skeleton, socket)` | 이름·노드 참조·유효한 offset TRS 검사 |
| `BindSkeleton(shared, modelSkeleton)` | `SkeletonBinding::ModelToShared/SharedToModel` 매핑. 일반 노드/누락된 공유 본은 `NoJoint` |
| `Scene::SetSharedSkeleton(id, handle)` | 모델 인스턴스에 공유 정의 연결/해제. 활성 Leader/Follower 관계가 있으면 변경을 거부함 |
| `Scene::SetLeaderPose(follower, leader)` | 최종 본 행렬의 source 설정. `NoObject`는 독립 Player 복원 |
| `Scene::EvaluatePose(id)` / `GetModelBounds(id)` | Leader까지 해석한 model-space Pose / Morph를 포함한 bounds 값 반환 |
| `Scene::SetSocket(id, socket)` / `GetSocket(id, name)` | 인스턴스 소켓 정의/override 및 유효 정의 조회. 인스턴스 정의가 공유 정의보다 우선함 |
| `Scene::RemoveSocket(id, name)` | 인스턴스 정의만 삭제함. 공유 정의가 있으면 복원하며, 대체 정의 없이 부착 중이면 거부함 |
| `Scene::GetSocketWorldTransform(id, name)` | 최종 Pose·객체 계층·socket offset을 포함한 world 행렬 |
| `Scene::CreateAttachmentNode(parent, socket, relative={}, name={})` | 모델 없는 부착 노드 생성. 아래에 모델·하위 노드 배치 가능 |
| `Scene::AttachToSocket(id, parent, socket, relative={})` | 기존 객체를 지정 소켓에 부착. 기본 상대 TRS는 identity로 snap함 |
| `Scene::DetachFromSocket(id, keepWorld=true)` | Scene root로 분리. false는 현재 상대 TRS 유지, true는 world TRS 보존 |
| `Scene::SetWorldTransform(id, world)` | 일반 부모 또는 애니메이션 socket frame을 포함하여 local TRS 계산 |
| `AnimationPlayer::GetBounds(pose)` | 지정한 model-node 순서 Global 행렬과 해당 Player의 Morph weight로 bounds 계산 |
| `InspectJoint(scene, id, joint)` | Leader를 포함한 local/global·해당 메시의 skin palette 진단 (`minvex::debug`) |

공유 매핑은 `IsJoint=true` 본의 유일한 이름, 가장 가까운 부모 본 이름과 model-space 기준 행렬을 검사함. 기준 행렬 오차는 요소별 `1e-5 × max(1, abs(a), abs(b))` 이내여야 함. 노드/팔레트 순서 차이와 조상 본을 유지한 부분 Skeleton은 허용함. Follower가 사용하는 모든 본은 Leader에도 있어야 하며 미등록 추가 본·다른 기준 자세·계층 변경은 거부함. 이 API는 리타기팅을 수행하지 않음. 메시 고유의 일반 노드는 Follower 기준 local 행렬을 유지하며, 매핑된 부모 본 아래에 있으면 함께 움직임.

```cpp
#include <minvex/Scene.h>

// scene과 유효한 ModelHandle bodyModel/clothingModel/weaponModel을 준비한 뒤:
auto shared = lv::CreateSharedSkeleton(bodyModel->Skeleton, {{"Weapon", "RightHand"}});
auto body = scene.AddModel(bodyModel);
auto clothes = scene.AddModel(clothingModel, {}, body);
scene.SetSharedSkeleton(body, shared);
scene.SetSharedSkeleton(clothes, shared);
scene.SetLeaderPose(clothes, body);
auto slot = scene.CreateAttachmentNode(clothes, "Weapon", {}, "Weapon slot");
scene.AddModel(weaponModel, {}, slot);
scene.GetAnimation(body).Play(0);
scene.UpdateAnimations(.016); // Socket 갱신 호출은 필요 없음
auto finalPose = scene.EvaluatePose(clothes);
scene.DetachFromSocket(slot); // world TRS를 보존하여 root로 분리
scene.AttachToSocket(slot, clothes, "Weapon"); // identity offset으로 다시 장착
```

Leader 관계와 Transform 부모 관계는 별개임. 의상이 Body world transform을 따르려면 부모도 Body로 설정함. Bone matrix는 각 객체의 model-space 기준이며 Body의 world transform을 중복 적용하지 않음. 부착 행렬은 `parentWorld × resolvedPose.Global[joint] × socket.LocalTransform × child.LocalTransform`이고 하위 자식에도 누적됨. 일반 `SetParent()`는 소켓 부착을 해제하고 현재 local TRS를 유지함. 부모의 Visible=false는 부착 subtree도 숨기지만 Transform 부모가 아닌 숨겨진 Leader는 보이는 Follower를 계속 구동함.

Follower는 자체 애니메이션 Player의 TRS·Morph 재생과 이벤트 수집을 멈추고 Leader의 최종 Clip/Cross-fade/Blend Tree → Additive → 수동 override 결과를 사용함. Follower Player는 dormant 상태로 보존되며 직접 수정은 독립 상태에만 적용됨. Follower의 Morph weight 조회·수동 override, 재질, geometry, inverse bind는 자체 모델을 사용함. Leader 연결/해제는 Follower의 pending event queue를 비우며 과거 이벤트를 복제하지 않음. 해제 후 다음 Scene Update부터 보존된 독립 Player가 다시 진행함. Leader chain은 허용하고 self/순환/다른 Scene ID는 거부함.

`CollectRenderItems()`는 한 번의 호출 안에서 Leader Pose를 한 번 평가하고 같은 모델의 Follower는 같은 `RenderItem::Pose` snapshot을 공유함. 다른 노드 순서의 Follower는 매핑된 snapshot을 생성함. snapshot은 `shared_ptr<const EvaluatedPose>`가 소유하므로 Scene 수정/삭제 후에도 유지할 수 있음. `RenderItem::Animation`·재질 포인터와 `GetSocket()` 참조는 Scene 편집/삭제 전까지 유효하며 장기 보관 시 복사함. Scene은 모델·공유 Skeleton handle을 강하게 보유하고 모델 원본·공유 Skeleton·Clip을 수정하지 않음. 같은 Scene/Player의 동시 수정·평가는 금지하며 불변 공유 정의는 다른 Scene에서 동시 조회/바인딩할 수 있음.

소켓 이름·대상 노드 이름은 NUL 없는 1~256 bytes임. 인스턴스 정의와 공유 정의는 각각 최대 256개임. 공유 소켓은 본을 대상으로 하며 해당 정의에 바인딩된 각 모델에 존재해야 함. 공유 정의 자체는 불변이고 인스턴스 override로 조정함. 부착 subtree 삭제는 일반 Scene subtree 삭제와 같으며, 삭제된 Leader를 참조하는 다른 subtree의 살아 있는 Follower는 독립 Player로 복귀함. 모델 교체/재임포트는 소켓·Shared Skeleton·Leader 본 요구와 기존 Animation 상태를 먼저 검증한 뒤 적용하며 실패 시 모든 인스턴스를 유지함.

잘못된 입력·누락된 소켓/본·호환성·순환·singular TRS는 `std::invalid_argument`임. world-preserving detach 또는 SetWorldTransform 결과에 shear가 있으면 TRS로 저장할 수 없어 변경 전에 거부함. `EditorDocument`는 공유 Skeleton·Leader·소켓·부착 API를 같은 인수로 제공하고 Result 오류 및 Undo/Redo를 적용함. 전체 Pose 저장은 Follower의 표시되는 최종 local TRS를 저장하며 local shear는 거부함. overrides-only 저장은 dormant 독립 Player의 override임. Viewer는 owner thread에서 `GetScene()`을 통해 사용함.

장면에 공유 스켈레톤 정의를 최대 1,024개까지 저장합니다. 본·기준 자세·공유 소켓을 기록하고, 불러올 때 인스턴스별 소켓 설정과 리더·변환 부모·부착 소켓을 복원합니다. 런타임 `ObjectId`는 새로 할당합니다. 참조가 모순되거나 순환이 있는 장면은 거부합니다. [장면 크기·계층 한도와 버전](#저장-형식과-호환성)

### Scene 사용자 키와 메타데이터

`Scene::SetUserKey(id, key)`는 객체에 Scene 내 고유 키를 설정합니다. 키는 대소문자를 구분하고 NUL 없는 UTF-8 최대 128바이트입니다. 빈 키는 기존 키를 해제합니다. `FindObjectByUserKey(key)`는 재개방한 Scene의 새 ID를 찾고, 키가 없으면 `NoObject`를 반환합니다.

`Scene::SetUserMetadata(id, key, value)`는 객체당 최대 32개의 문자열을 저장합니다. 키는 1–128바이트, 값은 최대 4096바이트의 NUL 없는 UTF-8입니다. `std::nullopt`는 항목을 삭제합니다. 소유 스레드에서 `GetObject(id)`의 `UserKey`와 `UserMetadata`를 읽습니다. 키 중복, 유효하지 않은 UTF-8 또는 ID는 `std::invalid_argument`, 메타데이터 개수 초과는 `std::length_error`입니다. 앱은 Scene을 다시 연 뒤 키와 메타데이터를 읽어 런타임 제어값을 복원할 수 있습니다. [Scene.h](../include/minvex/Scene.h) · [SceneIO.h](../include/minvex/SceneIO.h)

예제는 [Equipment](../examples/Equipment/Main.cpp), 설치 SDK 소비자는 [SdkConsumer/Equipment](../examples/SdkConsumer/Equipment.cpp)임. C++/Editor 기능을 제공하며 Python/JavaScript의 장착 제어 바인딩은 제공하지 않음.

### PBR Material

`MaterialAsset::Shading`은 `ShadingModel::Basic/Unlit/Pbr` 중 선택함. 기존 `Unlit=true` 플래그가 우선함. `MetallicFactor/RoughnessFactor`는 [0,1]이며, BaseColor texture는 sRGB·MetallicRoughnessTexture의 G/B는 linear로 처리함. 계산 시 roughness는 최소 .045로 제한함.

| 필드 | 사용 계약 |
| --- | --- |
| `EmissiveFactor`, `EmissiveStrength`, `EmissiveTexture` | 선형 RGB [0,1] × 유한한 0 이상의 강도 × sRGB 텍스처를 선형으로 디코딩한 RGB를 표면 발광으로 더함. 기본 RGB는 0, 강도는 1, 텍스처 생략 시 RGB는 1임. HDR 후처리를 적용하면 1을 넘는 발광 밝기를 톤 매핑함 |
| `OcclusionTexture`, `OcclusionStrength` | 선형 R과 [0,1] 강도로 전역 앰비언트만 감쇠함. 기본 강도는 1이며 텍스처 생략 또는 강도 0이면 전역 앰비언트를 그대로 사용함. 동일한 텍스처 인덱스를 `MetallicRoughnessTexture`에도 지정하면 R/G/B를 한 번에 읽음 |

glTF와 GLB는 발광 및 오클루전 재질과 `KHR_materials_emissive_strength`를 가져옴. 맵은 PNG/JPEG/WebP이며 재질의 다른 맵과 같은 UV 세트·`KHR_texture_transform`을 사용함. 해당 조건을 충족하지 않는 발광·오클루전 맵은 경고를 기록하고 재질 계수를 사용함. [glTF 재질 명세](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#materials) · [KHR_materials_emissive_strength](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_emissive_strength/README.md)

아래 코드는 유효한 `viewer`와 `ObjectId id`가 있는 함수 안에서 사용함. 공유 Asset 대신 객체의 재질 override를 수정함.

```cpp
auto material = viewer.GetScene().GetMaterial(id, 0);
material.Shading = lv::ShadingModel::Pbr;
material.MetallicFactor = .8f;
material.RoughnessFactor = .3f;
material.EmissiveFactor = {0.05f, 0.3f, 1.0f};
material.EmissiveStrength = 2.0f;
auto changed = viewer.SetMaterial(id, 0, material); // Result<void> 확인 필요
// viewer.ResetMaterial(id, 0)으로 원본 복원
```

직접광 PBR은 `QualityOverrides::Lighting=LightingMode::Advanced`와 `QualityOverrides::Pbr=true`를 사용합니다. 시작 프로파일과 High에서 활성화하며, Low·Medium 프리셋에서는 명시적으로 켤 수 있습니다. `QualityCapabilities::PbrLighting`을 확인하며 미지원은 거부하고 AllowFallback일 때만 Basic 재질 경로로 대체합니다. 환경 조명은 Low/Medium에서도 PBR 재질의 금속성·거칠기를 사용합니다. 직접광 PBR과 환경 조명을 모두 끄면 PBR 전용 셰이더와 텍스처가 생략됩니다. 직접광 PBR은 Directional/Point/Spot/Rect 직접광, 전역 Ambient, Normal Map, Skinning, Instancing, 그림자를 지원합니다.

`Scene`과 `EditorDocument`의 `SetMaterial`은 재질 전체를 교체하고 `ResetMaterial`은 원본을 복원합니다. 교체한 객체는 개별 드로 호출로 그리며 문서 편집은 실행 취소·다시 실행을 지원합니다. 일반 재질 변경은 Scene v13부터, 발광·오클루전 변경은 v19부터 저장합니다. 이전 파일에서 생략된 필드는 기본값을 사용합니다. 텍스처 맵에는 같은 모델에서 이미지를 디코딩한 텍스처의 인덱스를 지정하세요. 잘못된 색·강도·인덱스는 재질 검증 오류가 됩니다. 다시 가져올 때는 교체한 재질의 인덱스·이름과 텍스처 인덱스를 검사합니다. PBR 품질 설정은 Quality v2부터 저장합니다.

`MaterialAsset::AlphaBlend = true`와 음수 `AlphaCutoff`를 지정하면 기본색·정점색·텍스처의 알파를 곱해 straight alpha로 합성합니다. glTF `BLEND`는 이 모드로 가져옵니다. 불투명·마스크 메시를 제출한 뒤 블렌딩 프리미티브를 변환된 바운드 중심의 카메라 깊이순으로 그립니다. 블렌딩은 깊이를 테스트하고 개별 draw를 사용하며 그림자 캐스터에서 제외됩니다. 프리미티브 내부의 삼각형 순서는 메시 인덱스를 따르고, 파티클은 별도 패스로 합성됩니다. 비음수 `AlphaCutoff`와 `AlphaBlend`를 함께 설정하면 `std::invalid_argument`입니다. 블렌딩 재질 override는 Scene v17에 저장합니다. [Asset.h](../include/minvex/Asset.h)

### 환경 파노라마

`Scene::SetEnvironmentPanorama({image, rotationRadians, intensity})`는 Lit/Unlit 프레임에 배경을 그립니다. `image`는 가로 2–8192 픽셀의 2대1 equirectangular sRGB RGBA8 `std::shared_ptr<const lv::ImageAsset>`입니다. 위쪽 행은 +Y이며 −Z가 중앙입니다. Scene은 이미지 소유권을 공유하며 앱은 게시한 픽셀을 불변으로 유지합니다. 회전은 Y축 라디안, 강도는 [0,16]의 선형 RGB 배율입니다. 원근·직교 모두 카메라의 방향과 수직 FOV를 사용해 배경을 투영합니다. 이미지 크기는 유효 품질의 텍스처 한도를 따릅니다. 빈 이미지로 기본 배경색을 복구합니다. 형식이나 수치가 잘못되면 `std::invalid_argument`입니다. 파노라마는 런타임 배경이며 앱에서 장면을 열 때 설정합니다. [Scene.h](../include/minvex/Scene.h)

### 구형 대기와 볼류메트릭 구름

`Scene::SetAtmospherePreset(lv::AtmospherePreset::Day)`는 구형 대기와 태양·환경광 설정을 함께 적용합니다. `GoldenHour`와 `Night`도 사용할 수 있습니다. 개별 편집은 `GetAtmosphereSky()`로 설정을 복사한 뒤 `SetAtmosphereSky(sky)`로 적용합니다. Scene 소유 스레드에서 호출하며 값의 복사본을 저장합니다. 잘못된 수치나 방향을 전달하면 `std::invalid_argument`가 발생하며 기존 설정이 유지됩니다. [Scene.h](../include/minvex/Scene.h) · [Environment.h](../include/minvex/Environment.h)

대기 배경은 Lit/Unlit에서 런타임 파노라마보다 우선합니다. `SetAtmosphereSky(std::nullopt)`로 끄면 파노라마 또는 프레임의 배경색을 사용합니다. 태양 원반을 끈 경우에도 대기 산란은 `Scene::Sun.Direction`의 반대 방향에서 들어오는 빛을 사용합니다. 표면에서 태양 방향으로 투영한 구름의 밀도가 직사광을 감쇠하며, 메시 그림자와 함께 적용됩니다.

| 설정 | 단위와 범위 |
| --- | --- |
| `GroundLevelMeters` | 대기 해수면에 해당하는 Scene Y, −1,000,000~1,000,000m. 카메라의 대기 계산 고도는 1m~79.9km로 제한됩니다. |
| `Haze`, `Exposure` | 에어로졸 양 0~1, 배경 밝기 배율 0.05~8 |
| `MoonDirection`, `MoonAngularDiameterDegrees`, `MoonPhase` | 달을 향하는 유한한 월드 벡터, 지름 0.1~6°, 밝게 보이는 분율 0~1 |
| `StarsIntensity` | 야간 별 밝기 0~2 |
| `Clouds.Coverage`, `Clouds.Density` | 구름량 0~1, 광학 밀도 배율 0~3. 둘 중 하나가 0이면 구름 샘플링을 건너뜁니다. |
| `Clouds.BaseHeightMeters`, `ThicknessMeters`, `ScaleMeters` | 구름층 시작 고도 40~15,000m, 두께 100~8,000m, 수평 형태 크기 50~20,000m |
| `Clouds.WindMetersPerSecond`, `TimeSeconds` | 월드 X/Z 각 −60~60m/s, 0~86,400초 |
| `Clouds.Mode`, `Animate`, `ShadowStrength` | `Auto`, `Skybox`, `Volumetric` 중 하나. 자동 이동 여부와 직사광 감쇠 강도 0~1 |
| `ReflectionIntensity` | 하늘 정반사 배율 0~4. 0이면 기존 HDR·스튜디오 환경광 설정을 사용합니다. |

Auto에서 유효 텍스처 품질 Low는 구면에 투영한 단층 Skybox 구름을 사용합니다. Medium과 High는 구형 층 내부의 밀도와 빛을 샘플링합니다. 볼류메트릭 경로당 샘플 상한은 Low 20, Medium 36, High 56입니다. 활성화된 애니메이션은 `Scene::AdvanceAtmosphere(deltaSeconds)`로 갱신합니다. Standalone·Editor·Web의 프레임 루프와 `EmbeddedRenderer::Update`는 이 호출을 포함합니다. `Render`만 호출하는 앱은 시간을 직접 넘깁니다. On-Demand는 바람 때문에 화면이 달라지면 다시 그립니다.

활성 하늘은 PBR 표면에 사용할 카메라 기준 전천 반사 텍스처를 GPU에서 갱신합니다. 반사 방향은 표면 노멀을 따르고 거칠기에 따라 낮은 해상도로 필터링한 밉을 샘플링합니다. 유효 텍스처 품질 Low·Medium·High의 기본 해상도는 각각 128×64, 256×128, 512×256입니다. 네이티브 HDR 지원 장치의 Medium·High는 RGBA16F를 사용하며 Low와 WebGL2는 인코딩한 RGBA8을 사용합니다. 대상은 하늘·천체·구름의 정반사입니다. 물의 굴절, 물리 파동과 주변 메시 반사는 이 기능의 범위 밖입니다. 반사 배율, 구름 렌더 모드와 움직임은 Scene v28에 저장됩니다. v27은 저장 당시의 정적인 볼류메트릭 하늘로 복원됩니다.

```cpp
scene.SetAtmospherePreset(lv::AtmospherePreset::GoldenHour);
auto sky = *scene.GetAtmosphereSky();
sky.Clouds.Coverage = .48f;
sky.Clouds.WindMetersPerSecond = {7, 2};
sky.Clouds.TimeSeconds = 180;
sky.Clouds.ShadowStrength = .8f;
sky.ReflectionIntensity = 1.2f;
sky.MoonPhase = .62f;
scene.SetAtmosphereSky(sky);
```

### 수면

소스와 네이티브 SDK에 포함된 [Alpine Lake 시작 묶음](../examples/SceneStarters/AlpineLake.zip)을 풀고 두 Scene 파일과 `assets` 디렉터리를 함께 둡니다. `AlpineLake.mvxscene.json`은 전망대에서, `AlpineLake-Shore.mvxscene.json`은 얕은 물가에서 시작합니다.

현재 소스의 `Scene::SetWaterSurface()`는 XZ 평면에 수면 한 개를 배치합니다. 아래 예는 중심 높이 2m에 폭 24m, 깊이 16m의 수면을 만듭니다. `HalfSizeMeters`는 X·Z 방향 **반쪽 길이**입니다. Scene이 설정을 복사하며 소유 스레드에서 수정합니다. `std::nullopt`를 전달하면 수면을 제거합니다. [Environment.h](../include/minvex/Environment.h) · [Scene.h](../include/minvex/Scene.h)

```cpp
lv::WaterSurface water;
water.Center = {0, 2, 0};
water.HalfSizeMeters = {12, 8};
scene.SetWaterSurface(water);
```

각 반쪽 길이는 0.1~10,000m, `ClarityMeters`는 0.1~100m, `RippleStrength`는 0~1입니다. 잘못된 설정은 `std::invalid_argument`를 던집니다. Standalone 프레임 루프와 `EmbeddedRenderer::Update`는 물결 시간을 진행합니다. 직접 프레임을 갱신하는 호스트는 `Scene::AdvanceWater(deltaSeconds)`에 유한한 0 이상의 초를 넘깁니다. 수면이 있는 Scene의 저장 형식은 v29이며 설치 SDK의 CMake 변수 `Minvex_WATER_SCENE_VERSION`으로 지원 여부를 확인할 수 있습니다.

Lit에서 수면 위 카메라를 기준으로 불투명 장면과 알파 마스크 지오메트리를 평면 반사에 담습니다. 수면은 각도에 따라 반사량을 바꾸고, 파동으로 굴절 위치와 반사 방향을 흔듭니다. 네이티브 깊이 캡처를 지원하는 장치에서는 물을 그리기 전의 그림과 깊이를 사용해 바닥색 감쇠와 수심 색을 계산합니다. 깊이 캡처가 없는 장치에서는 일정한 근사 깊이로 굴절을 계산합니다. Low·Medium·High의 반사 해상도는 장면의 각 축 34·44·58%입니다. 수면 설정을 Edit/Undo할 수 있으며 자동 물결 재생은 Editor 문서를 변경 상태로 만들지 않습니다.

### HDR 환경 조명과 스튜디오

`Scene::SetEnvironmentLighting({.Studio=true})`는 내장 스튜디오를 선택합니다. `LoadEnvironmentMap(path)`로 Radiance HDR 파일을 열거나 `MakeEnvironmentMap(width, height, pixels)`에 선형 RGB를 넘겨 별도 환경 조명을 만들 수 있습니다. 입력은 가로 2–4096 픽셀의 2대1 equirectangular 파노라마입니다. 위쪽 행은 +Y, 중앙은 −Z입니다. 픽셀 채널은 유한한 [0,65504] 범위이며 HDR 파일은 최대 64 MiB입니다. 생성은 CPU에서 실행되며 입력은 호출이 끝날 때까지 유지합니다. 반환된 `EnvironmentMapHandle`은 불변이며 여러 Scene이 공유할 수 있습니다. [Environment.h](../include/minvex/Environment.h)

`EnvironmentLighting::RotationRadians`는 월드 +Y축 회전, `Intensity`는 선형 배율 [0,16]입니다. Scene 소유 스레드에서 설정합니다. `Map`과 `Studio`를 동시에 지정하거나 수치가 유효하지 않으면 `std::invalid_argument`이며 이전 설정이 유지됩니다. 빈 설정이나 강도 0은 환경 기여를 끕니다. `MakeEnvironmentMap`은 유효하지 않은 입력에 `std::invalid_argument`를 던집니다. 파일 열기·디코딩·자원 오류는 `LoadEnvironmentMap`에서 `Result`로 반환합니다.

환경 조명은 Lit의 PBR 재질에 확산광과 반사를 더합니다. 배경은 `SetEnvironmentPanorama`로 독립적으로 설정합니다. Low는 미리 계산한 확산광과 64×32 반사 텍스처의 샘플 하나를 사용합니다. 금속성·거칠기 텍스처와 같은 이미지에 들어 있는 오클루전을 읽습니다. 추가 HDR 렌더 타깃이나 조명 패스를 만들지 않습니다. 필터링 가능한 RGBA16F를 사용하면 반사 밉을 합쳐 21,848바이트이며, 지원하지 않는 장치에서는 선형 밝기 배율을 가진 sRGB 텍스처를 사용합니다. Medium·High 텍스처 품질은 장치 한도 내에서 128×64 반사 텍스처를 사용합니다. 직접광 PBR을 켜면 기존 BRDF와 재질 맵을 함께 평가합니다.

빈 Viewer에 처음 GLB/glTF를 추가하면 동기·비동기 로드 모두 기본 스튜디오를 선택합니다. 명시한 환경은 유지되며 `ViewerOptions::AutoStudioLighting=false`로 자동 선택을 끌 수 있습니다. Editor의 **Open Model**과 빈 장면에 첫 GLB/glTF를 가져와 배치하는 경로도 기본 스튜디오를 선택합니다. **Inspector → Environment Lighting**에서 선택·회전·강도를 편집할 수 있고 Undo/Redo를 지원합니다. 내장 프리셋은 Scene v23에 저장되며 이전 Scene은 저장된 조명으로 열립니다. 외부 HDR 핸들은 런타임 자원으로 앱에서 다시 설정합니다. Embedded에서는 Scene에 환경 조명을 설정한 뒤 기존 `Render` 호출로 전달합니다.

```cpp
#include <minvex/Scene.h>

lv::Scene scene;
scene.SetEnvironmentLighting({.Studio = true});
// Use the studio, or replace it with a Radiance HDR environment.
if (auto hdr = lv::LoadEnvironmentMap("studio.hdr")) {
    scene.SetEnvironmentLighting({.Map = hdr.Value(), .Intensity = 0.8f});
}
```

### Morph Target

`MeshPrimitive::MorphTargets`가 POSITION/NORMAL/TANGENT delta를 소유하고, `MeshAsset::MorphWeights`·`ModelNode::MorphWeights`가 기본값을 제공함. Node 값이 없으면 Mesh 기본값을 사용함. 공유 Asset을 바꾸지 않고 Player별·Node별 override를 적용함.

```cpp
auto& player = viewer.GetScene().GetAnimation(id);
auto weights = player.EvaluateMorphWeights(node); // 유효한 Morph mesh node ID
weights[0] = .7f;
auto changed = viewer.SetMorphWeights(id, node, weights); // Result<void> 확인 필요
// viewer.ClearMorphWeights(id, node)로 animation/default 값 복원
```

`AnimationPlayer::SetMorphWeights/ClearMorphWeights`, `Viewer`·`EditorDocument`의 같은 이름 Facade를 제공함. `ClearMorphOverrides()`는 전체 수동 weight를 지움. `MorphOverrides()`는 수동 상태, `EvaluateMorph(primitive, weights)`는 CPU 기준 MeshData를 반환함. weight는 각 target의 독립 가중치이며 합을 정규화하지 않음. 유한한 [-100,100]과 정확한 target 수를 요구함. ResetPose는 Morph override도 지우고, ClearOverrides/독립 Pose 파일은 Bone TRS만 다룸.

Mesh당 최대 8개 target이며 `ImportSettings::MaxMorphTargets`로 더 낮출 수 있음. 초과 입력은 ResourceLimit으로 거부하며 자르지 않음. Morph scalar sample도 MaxAnimationSamples에 포함하고 delta는 MaxResourceBytes 예산에 포함함. glTF sparse delta·Mesh/Node 기본값·STEP/LINEAR/CUBICSPLINE weight animation, FBX progressive shape의 target별 변환과 지정 bake rate를 지원함. FBX TRS/Morph는 같은 float key 시간표를 사용하고 반올림으로 겹친 key는 끝 값을 보존하며 합침. 원본 double duration은 유지하고 key가 duration을 넘지 않도록 처리함. geometry cache는 미지원임.

평가 순서는 Clip/Cross-fade/Blend Tree → 수동 weight override → GPU Morph → GPU Skinning임. Morph cross-fade도 live/frozen source·Pause·역재생을 따름. NORMAL/TANGENT를 정규화하고 누락 채널은 base 값을 유지함. GPU는 정점 remap과 일치하는 공유 storage buffer를 사용하며 Morph Mesh의 reduced LOD/instancing은 사용하지 않음. Bounds·Picking/Focus·Culling·Shadow·On-Demand·자원 비용에 변형을 반영함. GPU packed delta 비용은 정점×target×48 bytes임.

Scene v13는 node별 override와 frozen source Morph, layout signature를 저장함. 사용 중인 node/mesh·target 이름/순서·vertex 수·기본값 변경은 Reimport에서 거부함. Pose v1은 Morph를 저장하지 않음. 반환된 override 참조는 Player/Scene 편집 후 다시 조회하며 기존 owner-thread·오류 계약을 따름. `--morph` 렌더링 예제와 `examples/assets/MorphRibbon.gltf`를 제공함.

### 프레임 제어

소스의 `minvex_standalone --preset low --target-fps 0`은 Low 품질에서 소프트웨어 FPS 제한을 풀고 VSync를 사용합니다. macOS Metal에서는 디스플레이 주사율이 `TargetFps`의 배수일 때 디스플레이 링크에 해당 속도를 요청합니다. 활성 링크에서는 표시 타임스탬프로 프레임을 예약합니다. 창 가림이나 절전 상태에 따라 긴 프레임이 생길 수 있으며 VSync를 꺼도 주사율을 넘는 콜백 빈도는 보장되지 않습니다.

[Quality.h](../include/minvex/Quality.h)의 `RenderScheduler`는 caller thread에서 사용하는 CPU 값 타입임. `Due(now, targetFps)`로 제출 시점을 확인하고 `NeedsRender(mode, signature, dynamic)`로 On-Demand 갱신 필요 여부를 판단함. 실제 제출 뒤 `Submitted(now, signature)`를 호출하고 내용이 바뀌면 `Invalidate()`로 다음 프레임을 요청함. 시간은 유한한 0 이상 초, TargetFps는 0~240이며 0은 제한 없음임.

Viewer·Embedded의 `RequestRedraw()`는 다음 렌더링 가능 시점에 On-Demand 화면을 갱신합니다. Embedded에서 즉시 갱신이 필요하면 해당 `Render()` 호출의 `EmbeddedFrameOptions::ForceRedraw`를 설정합니다. `VSync`는 화면 동기화 요청이고 `TargetFps`는 새 장면 렌더링 빈도 제한입니다. Viewer에서 `VSync=true`와 `options.Quality.Overrides.TargetFps=0`을 함께 사용하면 디스플레이 주기에 맞춰 새 장면을 렌더링할 수 있습니다. Standalone에서 `OnFrame`과 `FrameLimit`은 새 장면 프레임을 기준으로 동작합니다. Embedded의 호출·Present 주기는 Host가 관리하며 실제 표시 간격은 OS·주사율·GPU 부하의 영향을 받습니다.

### Ambient / Point / Spot / Rect 조명

`Scene`는 `Sun`, 독립 `Ambient`, `PointLights / SpotLights / RectLights`와 `LocalShadowResolution`을 소유함. Scene과 같은 호출 스레드에서 수정하며 `ValidateLighting()`은 잘못된 값에 `std::invalid_argument`를 던짐. 렌더링·저장·Editor의 Result Facade도 이 검증을 수행함. 빛의 위치·방향은 world space이며 SceneObject의 부모/Animation을 자동으로 따르지 않음. 호스트가 frame callback에서 갱신할 수 있음.

실행 중인 Viewer/Embedded의 품질 적용에 잘못된 Scene 조명 값을 전달하면 `InvalidArgument`이며 이전의 유효한 품질과 렌더링 자원을 유지함. 잘못된 입력을 수정한 뒤 다시 적용하거나 렌더링할 수 있음.

| 타입 | 계약 |
|---|---|
| `AmbientLight` | `Color={1,1,1}`, `Intensity=0`. 전역 diffuse ambient이며 `Sun.Ambient`의 회색 계수와 더해짐. PBR 재질의 오클루전 맵은 이 합을 감쇠함. 독립 Ambient만 사용할 때는 `Sun.Ambient=0`으로 지정함 |
| `PointLight` | `Position`, `Color`, `Intensity=1`, `Range=10`, `Shadow`. 전 방향 조명이며 거리 `d`의 감쇠는 `max(1-d/Range,0)^2/(1+d*d)`임 |
| `SpotLight` | Point와 같은 위치·색·감쇠, `Direction={0,-1,0}`, `InnerConeRadians=.35`, `OuterConeRadians=.7`. 반각은 `0 <= inner <= outer < pi/2`, outer는 0보다 커야 함 |
| `RectLight` | `Position`, `Direction={0,-1,0}`, `Up={0,0,1}`, `Color`, `Intensity=1`, `Width=2 / Height=2`, `Range=10`, `TwoSided=false`. Width/Height는 전체 길이이며 0보다 크고 1,000,000 이하. Direction/Up은 유한하고 서로 독립인 비영 벡터여야 함 |

색·강도는 유한한 비음수이며 RGB는 linear임. 위치는 유한해야 하고 Range는 유한한 양수임. Intensity는 SDK의 RGB 강도 스케일이며 lumen/candela 단위로 교정한 계약은 아님. Point+Spot+Rect 합계는 `MaxLocalLights=8`, 그중 Rect는 `MaxRectLights=4` 이하임. Point/Spot/Rect 렌더링에는 Advanced lighting이 필요하며 Ambient와 Sun은 Basic에도 적용함. Unlit 재질은 조명의 영향을 받지 않음.

Rect는 균일한 사각형 방출면의 diffuse와 GGX specular를 근사 적분함. emission 방향 앞쪽에 빛을 내고 `TwoSided`로 양쪽을 선택함. 방출면의 가장 가까운 점과 수신점 사이의 거리에 따라 `max(1-d/Range,0)^2`로 줄어듦. GGX specular에는 `ShadingModel::Pbr`와 PBR 품질이 필요함. PBR이 켜져 있고 Rect 광원이 있는 동안 Renderer의 64×64 RGBA16F LTC lookup 두 개(64 KiB)를 메시가 공유함. `QualityCapabilities::RectAreaLighting`은 specular lookup에 필요한 filterable RGBA16F 지원을 나타냄. [LTC 면적광](https://github.com/selfshadow/ltc_code)

`LocalShadowSettings`는 Point/Spot에 속함. `Enabled=false`, `Filter=LocalShadowFilter::Pcf`, `NearPlane=.05`, `DepthBias=.005`, `SlopeBias=.02`가 기본값임. Filter는 Hard 또는 Pcf, near는 유한한 양수이며 Enabled이면 Range보다 작아야 함. bias는 유한한 비음수 **world distance**이며 Sun의 정규화 depth bias와 단위가 다름. 그림자를 켠 Point/Spot은 합계 `MaxShadowedLocalLights=4` 이하임. 사용 장면의 world scale에 맞게 near와 bias를 설정함.

Native local shadow에는 Advanced lighting, `Quality.Shadow != Off`, `QualityCapabilities::LocalShadowMapping`이 필요함. Point는 6개의 projective 방향, Spot은 1개의 perspective 방향을 공용 R32F+depth atlas에 배치하고 radial depth를 비교함. `Scene::LocalShadowResolution`은 각 면의 크기이며 128/256/512/1024, 기본 512임. Hard는 1회, Pcf는 3×3 비교이며 Point의 PCF는 인접 면으로 sample을 다시 투영함. Sun의 PCSS 선택은 local Filter를 바꾸지 않음. 조명 수·해상도로 인한 atlas와 렌더 타깃 합계가 기기 한도/attachment budget을 넘으면 `InsufficientResource`이며 해상도나 shadowed light 수를 줄여야 함. `LocalShadowResolution`과 local Filter는 Scene v13에 저장하고 Quality v2에는 저장하지 않음.

정적인 shadow map은 재사용하며 카메라·빛 색·강도·filter/bias만 바꾸면 다시 그리지 않음. 켜짐/꺼짐 또는 강도 0 전환은 atlas 구성을 바꿀 수 있음. 물체/pose/Morph/alpha material과 빛의 위치·방향·range·near가 바뀌면 해당 map을 갱신함. 같은 frame의 world/pose snapshot을 여러 shadow pass에서 공유하며 각 면의 frustum으로 caster를 걸러냄. 개별 map 갱신과 Skin/Morph·Alpha Mask·정적 instancing을 지원함. Scene 모델 자산은 다른 렌더링 경로와 같이 immutable 계약을 따름.

`EstimateQualityResources()`의 `QualityEstimate::LocalShadowFaces / LocalShadowResolution`은 atlas 배치 정보임. `Cost.RenderTargetBytes`에는 atlas의 R32F+depth와 빈 타일을 포함한 할당 면적을, `Cost.TextureBytes`에는 필요한 LTC lookup 64 KiB를 포함함. `current`에는 이전 추정 결과를 그대로 전달하며 이 필드와 Cost를 따로 수정하지 않음. `ReusedBytes / AdditionalBytes / TemporaryPeakBytes`는 이전 자원이 살아 있는 품질 전환의 논리 크기이며 driver 정렬·지연 해제·실제 VRAM 사용량은 아님.

Windows의 내장 shader는 빌드 때 DXBC로 컴파일함. macOS는 Metal source 경로를 유지하여 full Xcode 설치를 추가 요구하지 않음. 기기별 pipeline 초기화 비용과 native 실행 결과가 동일하다고 보장하지 않음. WebGL2는 local shadow를 제공하지 않음.

```cpp
auto& scene = viewer.GetScene();
scene.Sun.Ambient = 0;
scene.Ambient = {{.2f,.3f,.5f}, .25f};
lv::PointLight point;
point.Position = {0,2,0};
point.Shadow.Enabled = true;
scene.PointLights = {point};
lv::RectLight rectangle;
rectangle.Position = {0,3,0};
rectangle.Width = 3;
rectangle.Height = 2;
scene.RectLights = {rectangle};
scene.LocalShadowResolution = 256;
auto quality = lv::MakeQualityProfile(lv::QualityPreset::Medium);
auto result = viewer.SetQuality(quality); // Result<void> 확인
```

Editor Inspector는 Ambient와 Point/Spot/Rect의 편집·추가·삭제, local shadow 설정·해상도를 제공함. `EditorDocument::SetAmbientLight`, `SetLocalLights(points,spots,rects)`, `SetLocalShadowResolution`은 Undo/Redo와 실패 시 상태 보존을 제공함. 두 인자의 `SetLocalLights(points,spots)`는 기존 Rect를 유지함. Python은 같은 값 타입과 `viewer.scene.ambient / point_lights / spot_lights / rect_lights / local_shadow_resolution`을 제공하며 getter는 독립 복사본임. 수정한 복사본을 property에 다시 대입함. Web의 JavaScript binding에는 별도 조명 편집 API가 없음.

### PCSS Shadow

단일 Directional Sun의 직교 그림자에 blocker search → 거리별 penumbra → 가변 반경 PCF를 적용함. R32F raw map을 재사용하며 local shadow는 위의 독립 Hard/PCF atlas를 사용함. cascade는 제공하지 않음. Low는 Off, Medium은 Basic, High는 PCF 기본값을 유지하고 Custom에서 PCSS를 선택함.

| RenderSettings / QualityOverrides | 기본값 · 유효 범위 |
|---|---|
| `ShadowSourceAngle` | 전체 광원 각도 .535°, [0,20]°임. 0은 Basic과 같은 hard shadow임 |
| `ShadowBlockerSamples / ShadowFilterSamples` | 16 / 32, 각각 정수 [1,64]임 |
| `ShadowMaxFilterRadius` | 32, shadow-map texel 단위 [1,64]임 |
| `ShadowDepthBias / ShadowSlopeBias` | .0008 / .003, 정규화된 map depth 단위 [0,.1]임. Basic/PCF에도 적용함 |

```cpp
auto quality = lv::MakeQualityProfile(lv::QualityPreset::Medium);
quality.Overrides.Shadow = lv::ShadowMode::Pcss;
quality.Overrides.ShadowSourceAngle = 2.f;
quality.Overrides.ShadowBlockerSamples = 16;
quality.Overrides.ShadowFilterSamples = 32;
auto changed = viewer.SetQuality(quality); // Result<void> 확인 필요
// lv::SaveQuality(quality, "SoftSun.mvxquality.json")로 독립 저장함
```

직교 map의 선형 깊이를 world 거리로 변환하고 거리×tan(광원 각도/2)로 반경을 구함. 깊이의 perspective 나눗셈은 사용하지 않음. 고정 disk 샘플과 수신면 깊이 보정으로 프레임 간 패턴과 경사면 자기 그림자를 관리하며 맵 밖은 lit로 처리함. blocker가 없으면 완전한 lit, 최대 반경은 texel 기준으로 제한함. 동일한 Skinning·Morph·Instancing·Alpha Mask shadow pass를 사용하며 추가 attachment 메모리는 필요하지 않음.

`DebugView::ShadowBlockers / ShadowBlockerDepth / ShadowPenumbra / ShadowVisibility`는 각각 blocker 수/검색 수, 수신면 기준으로 보정한 평균 선형 깊이, 반경/최대 반경, 최종 가시성의 grayscale임. blocker가 없으면 깊이=1·반경=0임. 앞의 세 뷰는 PCSS, Visibility는 활성 shadow가 필요하며 부적합한 뷰/품질 전환은 `UnsupportedFeature`이고 이전 상태를 유지함. Editor Quality Settings와 Debugger에서 같은 설정·뷰를 제공하며 `minvex_rendering_enhancement --pcss`는 접촉·부유 그림자 예제임.

`ExpandQuality`는 유한하지 않거나 범위를 벗어난 값에 `InvalidArgument`를 반환합니다. `ResolveQuality`는 `QualityCapabilities::ShadowMapping`을 확인하며 지원되지 않을 때 `AllowFallback=true`인 경우에만 그림자를 끕니다. 설정값은 복사됩니다. 뷰어·에디터는 소유 스레드, 임베디드 렌더러는 그래픽 스레드에서 설정을 적용하세요. 렌더 패스 중에는 변경할 수 없습니다. 변경하면 다음 렌더링에서 화면을 새로 그립니다. PCSS 설정은 Quality v2부터 저장하며 v1 파일을 열면 기본값을 사용합니다.

### Python Binding

CPython 3.12에서 `import minvex as mvx`로 C++ 엔진을 사용합니다. 아래 명령은 Windows x64 또는 macOS Apple Silicon에서 현재 소스로 휠을 만들고 로컬 폴더에서 설치합니다. CMake, C++20 컴파일러와 플랫폼 SDK가 필요합니다. `MINVEX_BUILD_PYTHON=ON`에서만 pybind11이 필요하며 GPU 리소스 핸들·셰이더·Embedded Host는 Python에 노출하지 않습니다.

```sh
python -m pip wheel . --wheel-dir out/wheels
python -m pip install --no-index --find-links out/wheels --force-reinstall minvex==2.2.3
python python/examples/viewer.py examples/assets/MorphRibbon.gltf --frames 60
```

루트 `pyproject.toml`은 scikit-build-core로 네이티브 휠을 만듭니다. CPU 전용 휠은 `python -m pip wheel . --wheel-dir out/wheels-cpu -C cmake.define.MINVEX_BUILD_RENDERER=OFF`로 빌드하며 이 구성에서 `run()`은 `UnsupportedFeature`를 반환합니다. 같은 플랫폼의 두 휠은 버전과 이름이 같으므로 출력 폴더를 분리하세요. 설치 시 `--find-links`에 원하는 폴더를 지정합니다.

```python
import minvex as mvx

with mvx.Viewer() as viewer:
    model = viewer.add_model("character.glb")
    model.play_animation("Walk")  # index도 가능함
    quality = mvx.make_quality_profile(mvx.QualityPreset.Medium)
    quality.overrides.pbr = True
    viewer.set_quality(quality)
    material = model.get_material(0)
    material.shading = mvx.ShadingModel.Pbr
    material.roughness_factor = .3
    model.set_material(0, material)
    viewer.run(on_event=lambda e: print(e.occurrence.event.name))
```

| 대상 | 주요 API |
|---|---|
| `Viewer` | `ViewerOptions`, `add_model`, `scene`, `set_quality`, `quality`, `set_debug_view`, `frame_scene`, `request_redraw`, `run`, `request_close`, `is_running`, `close` |
| `Scene / Object` | `create_object`, `objects`, `object(id)`, `camera/sun`, `save/load`, `update_animations`; Object의 `id/name/transform/visible`, `set_parent`, `remove` |
| Animation / Blend Tree | `animation_clips`, `play_animation`, `pause/resume/stop_animation`, `seek_animation`, `animation_speed/loop/time`, `create_blend_tree(BlendTreeDesc)`, `play_blend_tree`, `set_blend_parameter`, `seek_blend_tree`, `blend_weights` |
| Pose / Additive | `skeleton_nodes`, `reference_pose`, `capture_pose`, `apply_pose/reset_pose`; `set/restore/clear_additive_animation`, `additive`, `set_additive_weight/mask`, `seek_additive` |
| Morph / Material | `morph_nodes`, `get/set/clear_morph_weights`; `get/set/reset_material`, `Material`의 PBR·texture·alpha 필드와 `emissive_factor/emissive_strength/emissive_texture/occlusion_strength/occlusion_texture` |
| Quality / Event | `make_quality_profile`, `QualityProfile.overrides`, `expand/save/load_quality`; `AnimationEvent`, `set/reset_animation_events`, `poll/dispatch_animation_events`, `clear_animation_events` |

`Vec3`·`Quaternion`·`Transform`·Camera·Material·Quality·프레임/이벤트는 값 타입임. `model.transform`·`get_material()`·`scene.camera` 조회값을 수정한 뒤 다시 대입/설정해야 반영함. Clip 이름이 중복이면 index를 요구함. Morph node ID와 기본/현재 weight는 `morph_nodes`로 조회함. PBR 렌더링에는 C++과 같이 Advanced lighting·Pbr 품질 설정이 필요함.

`set_additive_animation(clip, weight=1, reference=Pose(), mask=[])`는 TRS 레이어 1개를 설정함. 빈 reference는 Skeleton reference이며 `reference_pose`·`capture_pose()` 또는 `Pose/PoseJoint`로 full/partial 기준을 지정함. `skeleton_nodes`는 node/name/parent/editable/is_joint 복사본이며 root parent는 None임. 비어 있지 않은 mask는 읽기 전용 노드도 포함한 전체 노드 수와 길이가 같아야 함. `additive`는 없으면 None, 있으면 독립 `AdditiveAnimationState` 복사본임. 수정한 time/speed/loop/weight/state/reference/joint_mask는 `restore_additive_animation(state)`로 검증·반영함. `Pose.joints`도 목록을 수정한 뒤 재대입함. 잘못된 mask·기준 Pose·시간은 기존 레이어를 유지하며 `InvalidArgument`임. Pause/Resume/Stop·수동 Pose override 순서는 C++ 계약과 같음.

Viewer가 C++ 소유자이며 Scene/Object는 약한 핸들임. Viewer 소멸·`close()` 후 접근은 `InvalidState`, 제거된 객체 접근은 `InvalidHandle`임. id는 식별자 값으로 유지됨. Scene load는 ID를 재매핑하고 이전 핸들을 무효화하며 `run/dispatch` 밖에서 호출함. `close()`는 owner thread에서 반복 호출 가능하고 실행/dispatch 중에는 `InvalidState`임. 실행 중에는 `request_close()` 후 run 반환 뒤 닫음.

생성 스레드에서 모델/Scene/애니메이션을 사용하며 위반은 `WrongThread`임. `request_close/is_running`만 다른 스레드에서 사용 가능함. macOS `run`은 main thread임. Blocking `run`·Import·파일 IO 중에는 GIL을 해제하고 Python callback은 owner thread에서 GIL을 확보함. `on_frame(viewer, info)` 뒤 `on_event(event)`를 전달하며 callback은 run 동안만 유지됨. 프레임·이벤트 복사본은 callback 반환·객체 삭제 후에도 유효함. 자동 애니메이션 진행을 끄려면 `advance_animations=False`임.

`mvx.Error`는 `RuntimeError` 계열이며 `code/message/hint/source_path`를 제공함. C++ Result·검증 예외를 변환하고 Python callback 예외는 `CallbackFailure`·`__cause__`로 원인을 보존함. Python 인수의 타입 오류는 `TypeError`일 수 있음. 이벤트 polling·수집 Seek·큐 배출·1회 전달은 기존 C++ 계약과 같으며 Python 객체를 저장 형식에 직렬화하지 않음.

### WebAssembly Binding

Emscripten 4.0.10·Embind·Sokol WebGL2의 별도 Web Host임. `MINVEX_BUILD_WEB`은 Emscripten에서 기본 ON이며 Native SDK·Python 구성은 기본 OFF임. Native Editor·WebGPU·pthread는 포함하지 않으며 COOP/COEP 없이 main thread에서 실행함. Fetch는 비동기이며 Import·Animation 평가는 C++ main thread 작업임.

셰이더 컴파일러 `sokol-shdc`는 빌드 호스트 기준으로 Windows·macOS·Linux x86_64/arm64에서 선택하며 고정 revision·SHA-256을 검증함. Emscripten 타깃 아키텍처와 구분함. 다른 호스트 또는 오프라인 빌드는 `MINVEX_SOKOL_SHDC`로 실행 파일을 지정함.

```sh
emcmake cmake -S . -B out/build/web -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF
cmake --build out/build/web --target minvex_web --parallel 4
python -m http.server 8000 --directory out/build/web/web
```

브라우저에서 `http://localhost:8000`의 파일 선택 예제를 실행함. 배포 파일은 `minvex-native.js/.wasm`, `minvex.js`, `index.html`임. HTTP(S)에서 Wasm MIME을 `application/wasm`으로 제공함. `cmake --install out/build/web --prefix out/web-sdk --component web`으로 라이선스와 함께 설치함.

```javascript
import {createViewer} from './minvex.js';
const viewer = await createViewer({canvas: document.querySelector('canvas'), quality: 'low'});
const model = await viewer.loadModel('./robot.glb');
if (model.info.clips.length) model.playAnimation(0);
// 종료 시 프레임·Fetch·입력·GPU·Embind 객체를 함께 해제함
viewer.dispose();
```

| 대상 | 주요 API |
|---|---|
| Viewer | `createViewer({canvas, quality, autoStart, onEvent, onError})`, `start/stop/render`, `setCamera/frameScene`, `setQuality/quality`, `sceneCommand/sceneQuery`, `pollAnimationEvents`, `dispose` |
| Asset | 비동기 `loadModel(url, options)`, `loadBuffer(bytes, {name, files, resolve})`, `loadFiles(FileList, {entry})`임. GLB·외부 glTF의 buffers/images·base64 URI를 지원함 |
| Object | `info`, `clone/remove`, `setTransform({position, rotation, scale})`, `setMaterial({baseColor, metallic, roughness, unlit, emissiveFactor, emissiveStrength, occlusionStrength}, index)`임. 발광색은 선형 RGB 배열이며 맵은 모델에서 가져옴 |
| Animation | `play/pause/stop/seekAnimation`, `setAnimationSpeed`, `setMorphWeights/clearMorphWeights`, `playBlendTree`, `setBlendParameter/seekBlendTree`, `setAdditiveAnimation/setAdditiveWeight/seekAdditive/clearAdditiveAnimation`, `setAnimationEvents`임 |

`info`는 Transform·Clip·Node별 Morph weight·시간·Blend weight의 복사본임. Blend Tree description은 `kind: '1d'/'2d'`, `parameterX/parameterY`, `samples: [{clip, x, y}]`임. Additive의 `clip, weight=1, mask=[]`는 Skeleton reference를 기준으로 함. `seekAnimation(time, collect=false)`는 기본 무발생이며 이벤트는 `onEvent` 또는 polling으로 배출함. Clip·Node·Material index와 정수 품질 설정은 소수점·범위 초과 값을 `InvalidArgument`로 거부하며 다른 대상이나 적용 상태를 수정하지 않음.

메모리 입력은 임시 MEMFS에 복사한 뒤 기존 Importer를 호출하고 파일을 제거함. `files`는 URI→typed array의 Object/Map이며 `resolve(uri, absoluteURL, signal)`로 의존성을 제공할 수 있음. URL 로딩은 상대 URI를 원래 URL 기준으로 Fetch하고, File Input은 선택한 파일·상대 경로·유일한 basename으로 해석함. 네트워크/file URI를 C++ 파일 경로로 전달하지 않음. ArrayBuffer/typed array의 추가 소유 복사 전에 파일당 64 MiB·의존성 합계 128 MiB를 검사하며 초과는 `InsufficientResource`임. Import는 이미지 최대 4096·정점 50만을 허용함. JavaScript `load`/`clone`은 C++에서 만든 객체를 포함해 Scene에 객체가 256개 있으면 추가 생성을 거부함. dispose 후 resolver가 완료되어도 다음 의존성 요청이나 데이터 복사·Import를 진행하지 않음.

WebGL2는 Skin당 48관절까지 GPU 스키닝을 사용하고, 49~128관절은 CPU에서 스키닝한 정점을 객체·노드별 GPU 스트림으로 전달합니다. 한도는 `quality.maxSkinJoints`와 `quality.maxCpuSkinJoints`에서 확인합니다. Morph는 스키닝 전에 합성하며 공유 Asset의 weight는 유지합니다. 직접광 PBR·Normal Map·Static Instancing·Frustum Culling을 재사용함. Canvas는 CSS pixel 기준임. `setCamera`는 position/target/up·projection·orthographicHeight·fovRadians·nearPlane/farPlane을 지원하고 입력은 드래그 Orbit·우클릭 Pan·휠 Zoom임.

품질은 `default`·`low`·`medium`·`high` 문자열 또는 `{preset, allowFallback, pbr, targetFps, resolutionScale, maxRenderHeight, shadow, postProcessing, fxaa, msaaSamples, onDemand}`입니다. `quality`를 생략하면 `default`를 사용해 PBR과 FXAA를 활성화합니다. Web 경로는 Shadow·HDR·BC3를 끄고 MSAA와 비등방성 필터를 1로 적용합니다. `allowFallback`은 기본적으로 true이며 장치 조정 내역은 품질 조회에 포함됩니다. false를 지정한 요청이 장치 기능을 초과하면 이전 설정을 유지합니다.

Viewer마다 독립 Wasm module·Canvas를 사용하며 같은 Canvas의 중복 소유는 거부함. 브라우저 GC에 GPU 해제를 맡기지 않고 `dispose()`를 호출함. Object는 약한 Viewer 참조이며 삭제 후 `InvalidHandle`, dispose 후 `InvalidState`임. 미완료 Fetch는 취소하며 File 읽기 중 dispose도 완료 후 `InvalidState`임. File 읽기 실패는 `AssetLoad`이며 cause를 보존함. context loss에서는 프레임을 멈추고 CPU Scene을 유지하며 복구 시 extension·GPU 자원을 재생성함. `MinvexError`의 `code/message/hint/sourcePath/cause`를 제공함. rAF 오류는 `onError` 또는 Canvas의 `minvexerror` 이벤트로 전달함. callback 실패는 `CallbackFailure`이며 이벤트 큐는 최대 1024개임. 초과 프레임은 오류로 중단하고 새 전달분은 저장하지 않으며 시간은 이미 진행된 상태임.

### C++ 장면 연결

`<minvex/WebScene.h>`를 포함하고 `lv::CreateWebSceneCallbacks()`를 한 번 정의합니다. 소스 파일을 `MINVEX_WEB_SCENE_SOURCES`에 전달하면 `minvex_web`과 함께 컴파일됩니다. 여러 소스는 세미콜론으로 구분하고, 상대 경로는 Minvex 소스 루트를 기준으로 합니다. 기본 Web 모듈은 이 설정을 비워 둡니다.

| 콜백 | 실행 시점 |
|---|---|
| `OnInitialize(Scene&)` | Viewer를 초기화할 때 한 번 실행합니다. 이때 절차 메시, 객체 계층, 카메라를 구성할 수 있습니다. |
| `OnFrame(Scene&, const ViewerFrameInfo&)` | 각 브라우저 틱이나 직접 `render()` 호출에서 그리기 전에 실행합니다. 기본 순서는 애니메이션 → `OnFrame` → 천 시뮬레이션입니다. `AdvanceAnimations`과 `AdvanceCloth`를 각각 `false`로 설정하면 콜백이 해당 단계를 직접 제어할 수 있습니다. `FrameNumber`는 0부터 시작하고, 크기는 품질 축소 전 Canvas 픽셀입니다. 첫 렌더와 크기 변경에 따른 렌더는 `DeltaTimeSeconds`가 0일 수 있습니다. |
| `OnCommand(Scene&, name, payload)` | JavaScript의 `viewer.sceneCommand(name, payload = '')` 호출을 동기적으로 처리하는 `Result<void>` 콜백입니다. 이름은 UTF-8 1~128바이트, payload는 UTF-8 최대 16,384바이트 문자열입니다. 명령 자체는 렌더를 예약하지 않으므로 정지 상태에서는 `render()`로 반영합니다. |
| `OnQuery(const Scene&, name)` | JavaScript의 `viewer.sceneQuery(name)` 호출에 `Result<std::string>`으로 응답합니다. 이름은 명령과 같은 한도를 사용하며 반환 문자열의 형식은 장면이 정합니다. 호출은 동기적이며 프레임을 진행하지 않습니다. |

콜백은 모두 선택 사항이며 Viewer마다 팩터리를 호출합니다. 상태는 콜백이 소유하고 Scene과 문자열 참조는 콜백 호출 중 사용합니다. 콜백은 브라우저 메인 스레드에서 실행되므로 같은 Viewer로 재진입하거나 렌더러를 직접 제어하지 않습니다. WebGL context 복구 시 Scene과 콜백 상태를 유지합니다. 해당 콜백이 없는 `sceneCommand`와 `sceneQuery`는 `UnsupportedFeature`를 반환합니다. 콜백이 반환한 실패는 `MinvexError`로 전달되며, 콜백이 던진 예외는 `CallbackFailure`, 메모리 할당 실패는 `InsufficientResource`가 됩니다.

아래 명령을 Minvex 소스 루트에서 실행하면 네이티브 Quick Start의 `ProceduralScene.h`를 브라우저에서 재사용합니다. `http://localhost:8000/procedural.html`에서 **Turn left**와 **Turn right**로 관절을 돌릴 수 있습니다. 이 예제는 `quality: {onDemand: true}`를 사용해 정지한 장면의 중복 렌더링을 줄입니다. 버튼을 누르면 `viewer.render(1 / 60)`으로 첫 동작을 즉시 표시하고 이후에는 프레임 루프에서 회전을 이어갑니다. 배포하려면 Web 컴포넌트를 설치한 뒤 `Web.html`을 설치된 `web` 폴더에 `procedural.html`로 복사합니다.

```sh
emcmake cmake -S . -B out/build/web-scene -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DMINVEX_WEB_SCENE_SOURCES=examples/QuickStart/WebScene.cpp
cmake --build out/build/web-scene --target minvex_web --parallel 4
cmake -E copy examples/QuickStart/Web.html out/build/web-scene/web/procedural.html
python -m http.server 8000 --directory out/build/web-scene/web
```

#### 브라우저 의상 피팅 예제

`MINVEX_WEB_WARDROBE_FITTING=ON`으로 빌드하고 [로컬 의상 피팅 예제](http://localhost:8000/wardrobe.html)를 엽니다. 데스크톱 예제와 같은 의상 GLB와 피팅 코드를 사용합니다. 애니메이션·발 IK → 현재 프레임의 하의 시뮬레이션 → 손 접촉 IK → 상의 시뮬레이션 순서로 진행합니다. 천과 IK는 브라우저 메인 스레드에서 실행합니다.

```sh
emcmake cmake -S . -B out/build/wasm-wardrobe -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DMINVEX_WEB_WARDROBE_FITTING=ON
cmake --build out/build/wasm-wardrobe --target minvex_web --parallel 4
python -m http.server 8000 --directory out/build/wasm-wardrobe/web
```

이 예제는 `MINVEX_WEB_SCENE_SOURCES`를 비운 별도 빌드 디렉터리를 사용합니다. 기본 동작이 제공되며, `MINVEX_WEB_WARDROBE_MOTIONS`에 `Walking.fbx`, `Slow Run.fbx`, `Stand To Sit.fbx`가 있는 디렉터리를 지정하면 해당 클립을 로드합니다. `cmake --install out/build/wasm-wardrobe --prefix out/wardrobe-web-sdk --component web`은 예제 페이지와 의상·선택한 동작을 담은 `minvex-native.data`를 Web 모듈과 함께 설치합니다.

### Embedded Runtime

호출 순서는 `Initialize()` → 프레임마다 `Update()/Render()` → 종료 시 `WaitIdle()/Shutdown()`임. Host가 창·이벤트·입력·device·target·Present를 관리함. resize 전에는 GPU 완료 대기 → `DetachTarget()` → Host target 교체 순서를 따름.

같은 device의 단일 mip/slice/sample 2D target, 1~8192 framebuffer pixels를 사용함. Color는 RGBA8/BGRA8 linear/sRGB, D3D11 depth는 D32_FLOAT 또는 D32_FLOAT_S8X24_UINT임. D3D11.1 immediate context의 Host state를 복원함. Metal은 borrowed queue로 순서를 연결하거나 별도 queue 사용 전에 Host가 동기화함. Scene depth 공유·alpha 합성은 지원하지 않음.

실제 통합 코드는 [Windows Host](../examples/EmbeddedViewer/MainD3D11.cpp) · [macOS Host](../examples/EmbeddedViewer/MainMetal.mm)를 참고함.

설치 SDK의 `minvex_quickstart_capture`는 Host 소유 RGBA8 텍스처로 `EmbeddedRenderer::Render()`를 호출한 뒤 CPU로 픽셀을 읽습니다. D3D11은 즉시 컨텍스트의 스테이징 텍스처를 복사·매핑하고 Metal은 `GetMetalCommandQueue()`로 받은 큐에서 텍스처를 버퍼로 복사한 뒤 완료를 기다립니다. 두 경로 모두 각 행의 패딩을 제거합니다. 픽셀 검사는 선형 RGBA8 값을 사용하고, 예제에서 PPM을 저장할 때는 RGB를 표시용 sRGB로 변환합니다. 비교할 카메라는 `Scene::MainCamera`, 애니메이션 시점은 `AnimationPlayer::Seek()`로 선택할 수 있습니다. [캡처 예제](../examples/QuickStart/FrameCapture.cpp)

## 빌드와 실행

설치 SDK에서 `QuickStart`는 뷰어와 GPU 예제, `SdkConsumer`는 [창 없이 모델을 처리하는 예제](#모델에서-장면을-만들고-다시-열기)로 각각 구성합니다. 소스에서 직접 빌드할 때는 [저장소 루트의 프리셋](../README.md#소스에서-빌드-및-실행)을 사용합니다.

### 설치 SDK로 첫 장면 빌드

네이티브 Release SDK에 `bin/minvex_quickstart`가 있으면 [기본 카메라 장면](../README.md#설치-sdk로-첫-장면-실행)을 바로 열 수 있습니다. 실행 파일이 없거나 예제 소스를 수정했다면 SDK 루트에서 아래 명령을 실행하세요. CMake 3.24 이상과 Ninja가 필요합니다.

**Windows x64**에서는 SDK 파일명에 표시된 `MSVC-19.xx`와 주·부 버전이 같은 컴파일러를 선택하고 x64 Developer PowerShell을 엽니다. [한글 경로와 컴파일러 설정](#windows-빌드-문제-해결)을 참고하세요.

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

### 설치 SDK의 추가 예제

`share/minvex/sdk-manifest.json`의 `quickStart`에서 장면 ID별 빌드 타깃(`target`), 시작 인자(`arguments`), 필요 컴포넌트(`requires`)와 누락 목록(`missing`)을 확인합니다. CPU 전용 SDK의 `quickStart`는 `null`입니다. 네이티브 SDK에서 `missing`이 비어 있으면 동봉 소스로 빌드할 수 있습니다. `executable`에 경로가 있으면 SDK 루트 기준으로 바로 실행할 수 있고, 빌드가 필요하거나 장면이 제외된 경우에는 `null`입니다.

아래 구성 명령의 `MINVEX_LIST_EXAMPLES=ON`은 이 설치본에서 사용할 수 있는 플러그인, 장면별 실행 방법과 제외 사유를 표시합니다. `find_package`가 설정하는 `Minvex_PLUGIN_COMPONENTS`는 설치된 모듈 전체이고 `Minvex_AVAILABLE_PLUGIN_COMPONENTS`는 현재 환경에서 사용할 수 있는 모듈입니다. 선택 컴포넌트는 `OPTIONAL_COMPONENTS`로 요청하고 `Minvex_<이름>_FOUND`와 `Minvex_<이름>_NOT_FOUND_MESSAGE`를 확인합니다. MuJoCo 4.1.0을 찾지 못하면 동역학과 해당 플러그인을 사용할 수 없습니다. `MINVEX_MUJOCO_ROOT`를 지정한 뒤 다시 구성하세요.

| 장면 ID | 실행 방법 | 추가 요구 사항 |
|---|---|---|
| `rack` | `minvex_rack --exercise`로 랙 배치와 전원 장애 시 가동 대수 확인 | `behavior`, `interaction`과 실행 파일 옆의 `rack.behavior.json` |
| `geometry` | `minvex_geometry_viewer --exercise`로 냉각 중단·부하 차단·복귀 확인 | `geometry` |
| `datacenter` | `minvex_datacenter --exercise`로 랙 선택과 과열 경고 확인 | `behavior`, `interaction`, `visualization`, `timeline` |
| `site` | `minvex_site --exercise`로 발전·배터리·차량 충전과 조명 확인 | `architecture`, `gis`, `exchange`와 실행 파일 옆의 `site.geojson` |
| `junction` | `minvex_lab`으로 도시 교통 열기. `--exercise`로 시점·승차·온도장 전환 확인 | `traffic`, `crowd`, `field`, `audio` |
| `smartstop` | [`minvex_smart_stop`](#스마트-정류장과-온도-입력)으로 온도 기록 재생과 A~D 외형 전환 | `traffic`, `crowd`, `field`, `rules`, `data_binding` |
| `thermal` | `minvex_lab --thermal`로 온도 실험 열기 | 교차로와 실행 파일을 공유하므로 시뮬레이션을 포함한 동일한 구성이 필요 |

네이티브 SDK 루트에서 [대표 예제의 빌드 타깃](#제품과-동작)을 선택합니다. 아래 명령은 산업용 로봇 암을 열고 대표 예제의 검사 결과를 `scene-results`에 저장합니다. `--target` 뒤의 이름과 실행 파일을 바꾸면 다른 장면을 열 수 있습니다. 경로 탐색은 `minvex_route`, 물리 실험은 `minvex_physics_lab`입니다.

**Windows x64**의 `windows-release` 프리셋은 첫 장면만 빌드합니다. 다른 예제에는 별도 빌드 폴더를 사용하는 `windows-release-examples`를 선택하세요.

```powershell
cmake -S share/minvex/examples/QuickStart --preset windows-release-examples -DMINVEX_LIST_EXAMPLES=ON
cmake --build build/windows-release-examples --target minvex_quickstart_procedural minvex_scene_check
./build/windows-release-examples/minvex_quickstart_procedural.exe
./build/windows-release-examples/minvex_scene_check.exe ./scene-results
```

**macOS Apple Silicon**에서는 추가 예제 옵션을 켭니다.

```sh
cmake -S share/minvex/examples/QuickStart -B build/macos-release-examples -G Ninja \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES=arm64 \
  -DCMAKE_PREFIX_PATH="$PWD" -DMINVEX_QUICKSTART_BUILD_EXTRAS=ON -DMINVEX_LIST_EXAMPLES=ON
cmake --build build/macos-release-examples --target minvex_quickstart_procedural minvex_scene_check
./build/macos-release-examples/minvex_quickstart_procedural
./build/macos-release-examples/minvex_scene_check ./scene-results
```

대화형 뷰어는 창을 닫으면 다음 명령으로 넘어갑니다. 창을 자동으로 닫으려면 `minvex_quickstart_procedural`에 `--frames 3`을 붙이세요. `minvex_scene_check`에는 D3D11(하드웨어 또는 WARP)이나 Metal이 필요합니다. [결과 읽기](#장면-설계와-검증)

### 보조 예제 빌드

[기능별 보조 예제](#기능별-보조-예제)의 정비·부품 검사·공장·착석 등 통합 뷰어는 `MINVEX_BUILD_COMPAT_EXAMPLES=ON`으로 추가합니다. 필요한 모듈이 SDK에 포함된 타깃만 생성됩니다. 전체 목록은 [CompatibilityTargets.cmake](../examples/QuickStart/CompatibilityTargets.cmake)에 있습니다.

**Windows 설치 SDK** 루트에서 정비 예제를 추가하려면 다음과 같이 구성합니다.

```powershell
cmake -S share/minvex/examples/QuickStart --preset windows-release-examples -DMINVEX_BUILD_COMPAT_EXAMPLES=ON
cmake --build build/windows-release-examples --target minvex_maintenance
```

**macOS 설치 SDK**에서는 [추가 예제](#설치-sdk의-추가-예제)의 구성 명령에 `-DMINVEX_BUILD_COMPAT_EXAMPLES=ON`을 더하세요. 두 플랫폼 모두 `MINVEX_QUICKSTART_BUILD_EXTRAS=ON`을 유지합니다.

**소스 루트**에서는 `MINVEX_BUILD_EXAMPLES=ON`과 함께 `MINVEX_BUILD_COMPAT_EXAMPLES=ON` 또는 `BUILD_TESTING=ON`을 지정합니다. 소스의 `minvex_wardrobe_reference`에도 같은 조건이 적용됩니다. [`SdkConsumer`](../examples/SdkConsumer/CMakeLists.txt)의 독립 빌드는 이 옵션과 무관합니다.

### MuJoCo 예제 빌드

[공식 MuJoCo 4.1.0](https://github.com/google-deepmind/mujoco/releases/tag/4.1.0)을 별도로 준비하고 `MINVEX_MUJOCO_ROOT`에 Windows ZIP을 푼 SDK 루트 또는 macOS의 `mujoco.framework` 상위 디렉터리를 지정합니다. 아래 명령은 Minvex 소스 루트에서 실행합니다.

```powershell
cmake --preset windows-release -DMINVEX_BUILD_COMPAT_EXAMPLES=ON -DMINVEX_BUILD_ROBOTICS=ON -DMINVEX_BUILD_VEHICLES=ON '-DMINVEX_MUJOCO_ROOT=C:/sdk/mujoco-4.1.0'
cmake --build --preset windows-release --target minvex_robot_workcell minvex_vehicle_demo
./out/build/windows-release/bin/minvex_robot_workcell.exe ./examples/assets/RobotWorkcell.xml
./out/build/windows-release/bin/minvex_vehicle_demo.exe ./examples/assets/VehicleCar.xml
./out/build/windows-release/bin/minvex_vehicle_demo.exe ./examples/assets/VehicleMotorcycle.xml --bike
```

Apple Silicon에서는 `macos-release` 프리셋과 해당 출력 경로, 확장자를 뺀 실행 파일명을 사용합니다. 로봇·차량 모듈이 포함된 설치 SDK에서는 `MINVEX_MUJOCO_ROOT`를 설정한 다음 차량은 [추가 예제](#설치-sdk의-추가-예제), 로봇 작업 셀은 [보조 예제](#보조-예제-빌드)에서 해당 타깃을 빌드합니다.

### Windows 빌드 문제 해결

- **툴셋과 런타임**은 SDK의 `share/minvex/sdk-manifest.json`에 맞춥니다. `cl /Bv`에서 확인한 MSVC의 주·부 버전이 `msvcToolset`과 같아야 합니다. Release SDK는 `/MD`를 사용합니다. 구성 중 `C1902`가 발생하면 새 빌드 폴더와 [`-DCMAKE_TRY_COMPILE_CONFIGURATION=Release`](https://cmake.org/cmake/help/latest/variable/CMAKE_TRY_COMPILE_CONFIGURATION.html)를 지정합니다.
- **복사한 예제**는 구성 전에 `$env:MINVEX_SDK_ROOT`에 SDK 루트의 절대 경로를 지정합니다. 경로가 길면 구성 시 `-B C:/build/minvex`처럼 짧은 경로를 사용하고 `cmake --build C:/build/minvex`로 빌드합니다.
- **한글 경로**에는 `ninja -t wincodepage`에서 UTF-8을 보고하는 Ninja를 사용하세요. Windows 프리셋은 Developer PowerShell의 Visual Studio에 포함된 Ninja를 우선합니다. `-DCMAKE_MAKE_PROGRAM=<ninja.exe 경로>`로 직접 지정할 수도 있습니다. [SDK 연결](#sdk-연결)의 CMake 모듈이 지역화된 `/showIncludes`를 감지합니다.
- **콘솔 없는 자동화**는 설치 SDK의 `share/minvex/examples/QuickStart`로 이동해 다음 명령을 실행합니다. [PowerShell 도우미](../examples/QuickStart/Invoke-MinvexCMake.ps1)가 숨김 UTF-8 콘솔에서 CMake를 실행합니다. `-TimeoutSeconds`로 대기 한도를 정할 수 있습니다.

```powershell
$minvexCMake = (Get-Command cmake.exe).Source
./Invoke-MinvexCMake.ps1 -CMake $minvexCMake -CMakeArguments @('--preset', 'windows-release')
./Invoke-MinvexCMake.ps1 -CMake $minvexCMake -CMakeArguments @('--build', '--preset', 'windows-release')
```

### 소스에서 SDK 설치와 테스트

저장소 루트에서 아래 명령으로 Release 전체를 빌드·검사하고 `out/sdk-native`에 설치합니다. Apple Silicon에서는 프리셋 이름과 출력 경로의 `windows-release`를 `macos-release`로 바꿉니다. 설치 SDK로 외부 프로젝트를 빌드할 때는 설치 루트를 `CMAKE_PREFIX_PATH`에 지정합니다.

```sh
cmake --preset windows-release
cmake --build --preset windows-release --parallel 4
ctest --preset windows-release --output-on-failure
cmake --install out/build/windows-release --config Release --prefix out/sdk-native
```

창과 GPU 픽셀을 검사하려면 구성할 때 `-DMINVEX_ENABLE_RENDER_SMOKE_TEST=ON`을 지정하세요. 개별 예제와 추가 데스크톱 검사는 `-DMINVEX_ENABLE_EXTENDED_TESTS=ON`을 함께 사용합니다. 창 없는 환경은 `cmake --preset core-only`로 CPU 전용 구성을 선택할 수 있습니다.

`out/build/windows-release/bin` 또는 `out/build/macos-release/bin`에는 독립 모델 뷰어 `minvex_standalone`, 편집기 `minvex_editor`와 예제 실행 파일이 생성됩니다. `minvex_standalone`은 모델 경로 뒤에 `--view top`으로 시작 시점, `--environment studio.hdr`로 환경광을 지정합니다. 실행 중 `1`~`7`은 원근·정면·후면·좌측·우측·상면·하면, `F`는 전체 장면 맞춤입니다. `minvex_rendering_enhancement --preset high --pbr-on`과 `--pbr-off`로 재질 표현을 비교할 수 있습니다.

### CPU 장면 성능 측정

`minvex_scene_benchmark`는 모델 로드와 장면 구성, 애니메이션 갱신과 렌더 목록 생성, 지형 표면 선택 시간을 JSON으로 출력합니다. 스키닝과 애니메이션 클립이 있는 모델을 입력하세요. Windows x64에서 소스 루트 기준 예입니다.

```powershell
cmake --preset windows-release -DMINVEX_BUILD_BENCHMARKS=ON
cmake --build --preset windows-release --target minvex_scene_benchmark
./out/build/windows-release/benchmarks/Minvex/minvex_scene_benchmark.exe examples/assets/AnimatedRibbon.gltf
```

Apple Silicon에서는 `macos-release` 프리셋과 확장자 없는 실행 파일을 사용합니다. CPU 전용 빌드에서도 같은 타깃을 사용할 수 있습니다. 설치 SDK에서는 `<sdk>/share/minvex/benchmarks/Minvex`를 CMake 소스 디렉터리로, `<sdk>`를 `CMAKE_PREFIX_PATH`로 지정합니다.

입력 모델을 공유하는 인스턴스 1,000개가 첫 클립을 같은 시점부터 재생합니다. 지형은 별도의 고정 장면입니다. 두 작업 모두 최초 호출을 `firstMs`로 분리하고 이후 60회에서 평균과 95백분위 시간을 구합니다. 빌드 구성과 모델 해시가 같은 결과끼리 비교하세요. GPU 제출과 화면 표시 시간은 포함하지 않습니다.

### Windows 앱의 시작 시간과 배포 크기

Windows x64에서 Minvex 2.1.0과 2.2.x 네이티브 Release SDK를 각각 압축 해제합니다. 두 SDK의 MSVC 도구 집합과 동봉 모델이 같아야 합니다. D3D11을 사용할 수 있는 대화형 데스크톱에서 CMake, Ninja, Python 3.10 이상, PowerShell 7을 준비하고 Visual Studio x64 개발자 PowerShell을 엽니다. 아래 명령은 2.2 SDK 설치 폴더에서 실행합니다.

```powershell
python share/minvex/benchmarks/Minvex/Startup.py --baseline C:/sdk/2.1 --candidate . --output C:/measure/startup
python share/minvex/benchmarks/Minvex/Startup.py --verify --output C:/measure/startup
```

첫 명령은 새 출력 폴더에 같은 소스로 두 앱을 빌드합니다. `MaintenanceGearbox.glb`와 `MorphRibbon.gltf`를 버전별로 각각 6회 실행하고 회차마다 실행 순서를 바꿉니다. `--rounds`에는 2~100 범위의 짝수를 지정할 수 있습니다. 측정 중에는 창을 가리거나 포커스를 옮기지 마세요. 두 번째 명령은 저장한 원본과 `comparison.json`을 대조합니다.

- `importMs`는 새 프로세스에서 빈 `lv::AssetRegistry`의 첫 `LoadModel` 호출 시간입니다. 운영체제 파일 캐시는 유지합니다.
- `firstVisibleMs`는 프로세스 실행 요청부터 Low 1280×720 전경 창에서 모델을 처음 확인한 시점까지의 상한입니다. 데스크톱 합성 대기와 픽셀 읽기 시간이 포함됩니다. 창 내부의 축소 이미지와 렌더링 정보를 함께 저장합니다. 첫 그리기 전 콜백까지의 시간은 `firstCallbackMs`로 따로 기록합니다.
- `totalBytes`는 실행 파일과 두 모델, 라이선스 및 외부 고지를 담은 `player` 폴더의 비압축 크기입니다. Windows, D3D11 드라이버, Microsoft Visual C++ x64 재배포 패키지는 설치 전제 조건입니다. 보고서의 차이는 2.0.0을 기준으로 계산하며 시간과 크기의 합격 기준은 지정하지 않습니다.

## macOS Metal 실행 조건

macOS Metal 경로는 macOS 14.0 이상·Apple Silicon arm64를 대상으로 함. macOS preset은 `arm64`·`CMAKE_OSX_DEPLOYMENT_TARGET=14.0`을 지정함. Intel Mac용 바이너리는 제공하지 않음.

- **빌드:** `CMAKE_OSX_ARCHITECTURES=arm64`와 대상 환경에 맞는 macOS SDK·컴파일러·라이브러리를 사용함. 배포할 애플리케이션의 `CMAKE_OSX_DEPLOYMENT_TARGET`은 Host 프로젝트에서 설정함.
- **셰이더:** Metal 라이브러리는 런타임에 컴파일함. MSL 언어 버전을 명시적으로 고정하지 않음.
- **GPU 기능:** 초기화 후 `GetQualityCapabilities()`로 컬러·깊이·Shadow·HDR·BC3 포맷과 MSAA 지원 범위를 확인함. 품질 적용은 실제 컨텍스트의 capability와 `AllowFallback` 정책을 따름.
- **Embedded:** Host가 제공하는 `MTLDevice`·command queue·target의 GPU와 포맷을 사용함. owner-thread·target 수명·queue 동기화 계약을 충족해야 함.
- **Python:** macOS arm64용 CPython 3.12 wheel이 필요함. Windows용 wheel과 바이너리 호환되지 않음.

## 소유권과 스레드

| 대상 | 사용 규칙 |
|---|---|
| **Model / Animation** | `ModelHandle`은 변경할 수 없는 에셋의 수명을 유지하는 공유 참조입니다. 시간·포즈·블렌드·트리 파라미터와 위상·가산 레이어는 플레이어마다 독립적입니다. 같은 플레이어를 동시에 수정하거나 평가하지 마세요. |
| **Scene / EditorDocument** | 한 스레드에서 사용하세요. 객체를 삭제하거나 장면을 교체하면 기존 참조가 무효가 됩니다. 문서 편집이 실패해도 이전 상태를 복원하는 과정에서 참조가 바뀔 수 있으므로 원소를 다시 조회하세요. |
| **Viewer** | 생성한 스레드에서 사용하세요. macOS의 `Run()`은 메인 스레드에서 실행합니다. 다른 스레드에서는 `RequestClose()`와 `IsRunning()`만 호출합니다. 독립 창의 실행 세션은 프로세스당 한 번입니다. |
| **EmbeddedRenderer** | 생성·사용·`Shutdown()`·소멸은 같은 렌더 스레드에서 수행합니다. 다른 스레드에서는 `IsInitialized()`만 호출합니다. 호스트가 제공한 자원은 사용이 끝날 때까지 호스트가 유지합니다. |
| **그래픽 세션** | 프로세스당 하나만 활성화할 수 있습니다. Standalone·Embedded·Editor 중 하나를 초기화해 사용하세요. |
| **AssetLoader** | `Submit()`·`Poll()`·`Cancel()`·`Forget()`은 여러 스레드에서 호출할 수 있습니다. 작업 스레드는 CPU에서 모델을 읽고, 장면 반영은 소유 스레드가 담당합니다. `Cancel()`은 결과 게시를 취소하며 이미 실행 중인 파서는 완료될 때까지 동작합니다. |

## 오류 처리

[Result.h](../include/minvex/Result.h)의 `Result<T>`는 `if (result)` 또는 `HasValue()`로 성공 여부를 확인합니다. 성공하면 `Value()`를, 실패하면 `Error()`를 호출하세요. 잘못된 쪽을 호출하면 `std::logic_error`가 발생합니다. `Error`에는 `Code`, `Message`, `Hint`, `SourcePath`가 있습니다.

저장해 둔 `Result<T>`에서 `Value()`를 호출하면 내부 값의 참조를 얻습니다. 임시 객체나 `std::move(result)`에서 호출하면 값을 이동해 반환하며, `const` 우측값에서는 복사할 수 있는 `T`가 필요합니다. `Error()`도 우측값에서는 오류를 값으로 반환합니다.

| 오류 | 의미 |
|---|---|
| `InvalidArgument` · `InvalidHandle` · `InvalidData` | 잘못된 인수·핸들·파일/데이터 |
| `InvalidState` · `WrongThread` | 호출 순서·수명·owner thread 위반 |
| `AssetLoad` · `SceneIo` · `QualityIo` · `TelemetryIo` | Import 또는 파일 입출력 실패 |
| `UnsupportedFeature` · `InsufficientResource` | 미지원 기능 또는 리소스 부족 |
| `GraphicsInitialization` · `Rendering` · `CallbackFailure` | 그래픽 초기화·렌더링·callback 실패 |

뷰어와 파일 입출력은 주로 `Result`로 오류를 반환합니다. 하위 에셋·장면·애니메이션 API는 `ImportError`나 `std::invalid_argument` 같은 예외를 던질 수 있습니다. 메모리 할당 실패도 예외로 전파될 수 있으므로 애플리케이션 경계에서 처리하세요.

## 저장 형식과 호환성

SDK 버전과 파일 형식 버전은 독립적입니다. **Minvex 2.2.3은 Scene v1–v31을 읽습니다.** 저장할 때는 사용하는 기능에 필요한 버전 중 가장 높은 버전을 기록합니다. 다른 앱과 장면을 교환할 때는 해당 앱이 파일에 기록된 버전을 읽을 수 있는지 확인하세요.

| 형식 | 읽기 | 저장 기준 |
|---|---|---|
| **Scene** | v1–v31 | 기본 v13. 기능별 최소 버전은 아래 표에 있습니다. |
| **Pose** | v1 | v1. 대상 스켈레톤의 서명이 일치해야 합니다. |
| **Quality** | v1–v4 | 기본 v2. `Fxaa`를 명시하거나 렌더 배율이 100%를 넘으면 v3, `Ssao`를 명시하면 v4입니다. |
| **UI** | v1–v4 | 기본 v2. 숫자 필드는 v3, 바인딩 키는 v4입니다. |

| 장면에 저장하는 기능 | 필요한 Scene 버전 |
|---|---|
| 외부 모델 참조·계층·카메라·조명·포즈·클립·크로스 페이드·블렌드 트리·가산 레이어·이벤트 재정의·재질과 모프 재정의·공유 스켈레톤·리더 포즈·소켓 | v13 |
| 지형 격자 / 표면 / 세부 재질 | v14 / v25 / v26 |
| 파티클 효과와 시드 / 고급 파티클 / 충돌 그룹 | v15 / v16 / v18 |
| 사용자 키·메타데이터·알파 블렌딩 재정의 / 발광·오클루전 재정의 | v17 / v19 |
| 시네마틱 카메라 / 스튜디오 조명 | v20 / v23 |
| 기본 인체 / 의상 피팅 / 명시적 의상 자세 추종 | v21 / v22 / v24 |
| 구형 대기 / 동적 하늘 / 수면·256픽셀 초과 지형 타일 | v27 / v28 / v29 |
| 밀착 원단 / 원피스·후드 망토 | v30 / v31 |

**장면 파일**은 JSON 16 MiB, 객체 65,536개, 모델 4,096개, 계층 256단계까지 지원합니다. 지형 격자는 장면에 포함하고 일반 모델은 외부 파일을 참조합니다. 모델과 텍스처의 상대 경로는 실제 부모 디렉터리를 기준으로 계산하므로 macOS 디렉터리 링크와 Windows 정션을 통해서도 같은 파일을 참조합니다. 프로젝트를 옮길 때는 장면과 에셋의 상대 위치를 유지하세요.

불러올 때 `ObjectId`는 새로 할당합니다. 외부 데이터와 다시 연결하려면 [사용자 키](#scene-사용자-키와-메타데이터)를 사용하세요. 실행 취소 이력·UI 상태·텔레메트리는 Scene에 저장하지 않습니다. Scene·Pose·Quality는 임시 파일에 작성한 뒤 대상 파일을 교체합니다.

**모델 가져오기**에 쓰이는 `ModelAsset::ImportVersion`은 6입니다.

**품질 설정**에서 `MakeDefaultQualityProfile()`은 장치에 따른 대체를 허용합니다. 개별 Low·Medium·High 프리셋과 사용자 `QualityProfile`은 `AllowFallback=false`에서 시작하며 재정의가 있으면 Custom으로 표시합니다.

**정적 SDK**를 연결할 때는 아키텍처·컴파일러 툴셋·빌드 구성·C++ 런타임을 맞추세요. Windows에서는 SDK ZIP 이름과 매니페스트의 `msvcToolset`을 확인합니다. `find_package`는 컴파일러 ID와 MSVC 주·부 버전을 확인합니다. 전체 컴파일러 버전은 매니페스트의 `compiler`와 CMake의 `Minvex_COMPILER`에 있습니다. [프로젝트 설정과 버전 전환](#sdk-연결)

## 라이선스와 배포 고지

Minvex 자체 코드에는 Apache-2.0을 적용합니다. SDK와 Web 설치 폴더의 `LICENSE`·`NOTICE`, Python 휠의 라이선스 메타데이터와 파일을 함께 배포하세요. 외부 의존성과 자산에는 각각의 라이선스가 적용됩니다. 원문과 `versions.json` 고지를 확인하세요.

## 지원 범위

이 문서는 현재 소스의 공개 SDK API를 설명합니다. 플랫폼별 실행 요구사항은 [README](../README.md#실행-요구사항)를 참고합니다.

CPU 전용 SDK에서 네이티브 렌더러를 초기화하거나 실행하면 `UnsupportedFeature`를 반환합니다. [Python 휠](#python-binding)은 기본적으로 렌더러를 포함하며 `MINVEX_BUILD_RENDERER=OFF`로 CPU 전용 빌드를 선택할 수 있습니다.

[Web](#webassembly-binding)은 스킨당 관절 48개, CPU 모프와 LDR 출력을 지원합니다. 그림자·PCSS·HDR·BC3는 지원하지 않습니다. [모델 가져오기](#asset-로딩과-scene-구성)는 형식별 지원 범위와 진단 경고를 확인하세요. 메시 조명은 직접광과 전역 환경광을 지원합니다.
