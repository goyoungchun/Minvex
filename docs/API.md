# Minvex API

**C++20 Graphics SDK · Version 1.4.2 · Namespace `lv`**

모듈별 주요 타입과 API를 정리한 사용 안내임. 전체 선언은 연결된 공개 헤더에서 확인할 수 있음.

설치·실행 요구사항과 기능 개요는 [README](../README.md)를 참고함. 이 문서는 공개 API의 동작·한도·소유권·오류·호환성을 설명함.

## SDK 연결

```cmake
find_package(Minvex 1.0 CONFIG REQUIRED COMPONENTS viewer graphics)
include("${Minvex_DIR}/MinvexMSVCDependencies.cmake" OPTIONAL)
add_executable(my_viewer main.cpp)
target_link_libraries(my_viewer PRIVATE minvex::viewer)
```

| 통합 목적 | 요청할 component | 관련 예제 |
|---|---|---|
| 독립 창과 카메라·입력 | `viewer graphics` | [Standalone Viewer](#standalone-viewer) |
| 앱이 관리하는 GPU 타깃에 그리기 | `embedded graphics` | [Embedded Runtime](#embedded-runtime) |
| 모델 검사·변환, 장면 파일 입출력 | `assets` 또는 `scene_io` | [CPU 소비자](../examples/SdkConsumer/Cpu.cpp) · [Asset 로딩과 Scene 구성](#asset-로딩과-scene-구성) |
| 본·포즈·클립 평가 | `animation` | [Pose Blending Core](#pose-blending-core) |
| UI와 Scene·애니메이션 조작 | `viewer graphics` | [화면 UI](#화면-ui) |

각 모듈을 `minvex::<모듈명>`으로 연결합니다. `graphics`는 네이티브 그래픽 SDK를 확인하는 component입니다. `viewer`와 `embedded`는 CPU 패키지에서도 연결할 수 있고, 이 구성에서 창이나 GPU가 필요한 호출은 `UnsupportedFeature`를 반환합니다. MSVC·Ninja에서는 위의 설치 모듈을 `find_package()` 뒤에 불러와 헤더 의존성 추적을 설정합니다.

설치 SDK의 `Minvex_DATA_DIR` CMake 변수는 예제·라이선스·`sdk-manifest.json`이 있는 디렉터리를 가리킵니다. manifest의 `components` 배열에서 해당 패키지에 요청할 수 있는 component를 확인할 수 있습니다. Windows SDK에는 필요한 MSVC `major.minor`가 `msvcToolset`에 기록됩니다. `find_package()`가 다른 MSVC 계열을 진단하면 SDK에 맞는 도구 집합을 선택하거나 같은 릴리스 태그를 현재 컴파일러로 빌드합니다.

공개 헤더 경로는 `<minvex/...>`, CMake 옵션 접두사는 `MINVEX_`, SDK 데이터 경로는 `share/minvex`임. 이전 이름의 패키지·타깃·헤더 별칭은 제공하지 않으므로 SDK 소비자는 참조를 갱신하고 다시 빌드해야 함. 문서 형식은 새 저장 시 Minvex 식별자를 쓰며 이름 변경 이전의 Scene·Pose·Quality·Editor 설정 식별자는 읽기 호환을 유지함. C++ 네임스페이스는 기존 `lv`를 사용함.

## 기능을 조합하는 방법

먼저 결과를 어디서 사용할지 정하면 필요한 모듈과 갱신 시점을 좁힐 수 있습니다. 동일한 `lv::Scene`을 파일로 저장하거나 서로 다른 호스트에서 그릴 수 있습니다.

| 만들려는 결과 | 구현 흐름 | 따라갈 코드 |
|---|---|---|
| 모델 파일 일괄 처리 | `AssetRegistry::LoadModel`로 입력을 읽고 불변 모델을 검사합니다. 버전 비교에는 `CompareModelVersions`를 연결합니다. 이 조합의 CMake 컴포넌트는 `assets model_comparison`입니다. | [Asset 로딩](#asset-로딩과-scene-구성) · [비교 API](#모델-버전-비교) |
| 여러 모델을 담은 편집용 장면 | 모델마다 객체를 만들고 바운드로 배치한 뒤 `SetUserKey`, `FrameScene`, `SaveScene`을 호출합니다. 다시 열면 저장한 키로 새 객체 ID를 찾습니다. | [CPU 장면 생성 예제](../examples/SdkConsumer/ComposeScene.cpp) · [사용자 키](#scene-사용자-키와-메타데이터) |
| 입력에 반응하는 움직임·효과 | 입력 콜백이 동작을 선택하고 프레임 콜백은 경과 시간으로 장면을 갱신합니다. 애니메이션·천·파티클을 직접 진행하는 항목은 해당 `ViewerRunOptions::Advance*`를 끕니다. | [입력과 갱신](../examples/QuickStart/Procedural.cpp) · [스키닝](../examples/QuickStart/Skinning.cpp) · [파티클](../examples/Particles/Main.cpp) |
| 전신의 충돌 줄이기 | `MakeHumanoidIK()` 또는 직접 만든 `FullBodyIK`에 장애물을 추가하고 `SetFullBodyIK()`로 등록합니다. | [전신 충돌 회피 IK](#전신-충돌-회피-ik) · [의자 예제](../examples/QuickStart/SeatedAgent.cpp) |
| 재생 중 손·발을 목표에 맞추기 | 애니메이션 갱신 후 `EvaluatePoseBeforeIK()`에서 목표를 정하고 `SetIKTargets()`를 호출합니다. 이어서 천을 갱신하면 옷과 몸이 같은 자세를 사용합니다. | [두 뼈 IK](#런타임-두-뼈-ik) · [손과 허벅지 접촉 예제](../examples/QuickStart/WardrobeScene.h) |
| 경로 탐색 결과를 3D로 재생 | `lv::Simulation`에서 이동 명령과 고정 틱을 처리합니다. 에이전트의 위치를 Scene 객체에 반영하면 배치 실행과 대화형 재생에서 이동 로직을 공유할 수 있습니다. | [시뮬레이션 API](#시뮬레이션-에이전트와-경로-탐색) · [공장 예제](../examples/QuickStart/Factory.cpp) |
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

Editor에서 바로 열려면 [고산 측량 씬](#지형-격자와-측량)이나 [전망대·물가 씬](#수면)을 선택하세요. C++에서 동작을 구현할 때는 아래 예제 소스에서 시작하세요.

아래 타깃은 설치 SDK에서 빌드할 이름입니다. 첫 장면은 Quick Start 기본 구성, 다른 Quick Start 장면은 전체 예제 구성에서 선택합니다. 입력 파일 이름은 함께 제공되는 `examples/assets` 기준입니다. 필요한 컴포넌트와 저장 형식은 사용하는 SDK의 `share/minvex/sdk-manifest.json`에서 확인하세요. 창을 여는 앱은 `minvex::viewer`를 연결합니다. 아래의 추가 타깃은 해당 기능을 앱에 넣을 때 사용합니다.

| 하고 싶은 일 | 빌드 타깃과 소스 | 첫 공개 헤더 · 추가 타깃 | 실행 입력 |
|---|---|---|---|
| 창에 모델 표시 | `minvex_quickstart` · [Main.cpp](../examples/QuickStart/Main.cpp) | [Viewer.h](../include/minvex/Viewer.h) | `--frames 3` 또는 모델 경로 |
| 창 없이 GLB 검사 | `minvex_sdk_cpu` · [Cpu.cpp](../examples/SdkConsumer/Cpu.cpp) | [Asset.h](../include/minvex/Asset.h) · 모델 로드·검사는 `minvex::assets` | 모델 경로와 출력 디렉터리. SdkConsumer에서 빌드 |
| 창 없이 모델을 배치해 장면 저장 | `minvex_compose_scene` · [ComposeScene.cpp](../examples/SdkConsumer/ComposeScene.cpp) | [Viewer.h](../include/minvex/Viewer.h) · `minvex::viewer` | 출력 `.mvxscene.json` 경로, 모델 경로 한 개 이상. SdkConsumer에서 빌드 |
| GLB 정비 매뉴얼·부품 분해 | `minvex_maintenance` · [Maintenance.cpp](../examples/QuickStart/Maintenance.cpp) | [Viewer.h](../include/minvex/Viewer.h) · [Ui.h](../include/minvex/Ui.h) | `MaintenanceGearbox.glb`, 대체 모델은 `--replacement`로 지정 |
| 조립 부품 선택·측정 | `minvex_inspection_viewer` · [Inspection.cpp](../examples/QuickStart/Inspection.cpp) | [Inspection.h](../include/minvex/Inspection.h) · `minvex::inspection` | `SharedBox.glb` |
| 제품 옵션 적용 | `minvex_product_viewer` · [Product.cpp](../examples/QuickStart/Product.cpp) | [ProductConfigurator.h](../include/minvex/ProductConfigurator.h) · `minvex::product_configurator` | `AccessoryStand.mvxcatalog.json` |
| 장착 부품 표면 교차 검사 | `minvex_product_viewer` · [Product.cpp](../examples/QuickStart/Product.cpp) | [Inspection.h](../include/minvex/Inspection.h) · `minvex::inspection` | `GearboxInterference.mvxcatalog.json --inspect --part sensor clear` |
| 모델 두 버전 비교 | `minvex_comparison_viewer` · [Comparison.cpp](../examples/QuickStart/Comparison.cpp) | [ModelComparison.h](../include/minvex/ModelComparison.h) · `minvex::model_comparison` | `MaintenanceGearbox.glb`, 이어서 `MaintenanceGearboxAlt.glb` |
| 설비의 관절·센서 기록 재생 | `minvex_robot_replay` · [RobotReplay.cpp](../examples/QuickStart/RobotReplay.cpp) | [RobotReplay.h](../include/minvex/RobotReplay.h) · `minvex::robot_replay` | `RobotArm.mvxreplay.json` |
| 로봇 관절·접촉 동역학 | `minvex_robot_workcell` · [RobotWorkcell.cpp](../examples/QuickStart/RobotWorkcell.cpp) | [RobotSimulation.h](../include/minvex/RobotSimulation.h) · `minvex::robotics` | `RobotWorkcell.xml` · MuJoCo 4.1.0과 `MINVEX_BUILD_ROBOTICS=ON` |
| 자동차·모터사이클 주행과 노면 접촉 | `minvex_vehicle_demo` · [VehicleDemo.cpp](../examples/QuickStart/VehicleDemo.cpp) | [VehicleSimulation.h](../include/minvex/VehicleSimulation.h) · `minvex::vehicle` | `VehicleCar.xml` 또는 `VehicleMotorcycle.xml --bike` · `MINVEX_BUILD_VEHICLES=ON` |
| 한 캐릭터의 의상·성별·동작 선택 | `minvex_wardrobe_fitting` · [WardrobeFitting.cpp](../examples/QuickStart/WardrobeFitting.cpp) | `minvex::viewer` · `minvex::scene_io` · [Garment.h](../include/minvex/Garment.h) | 버튼으로 제자리 걷기·달리기·앉기와 착장 교체. `--precise`로 정밀 천 접촉 |
| 인체 착장 비교 / 접촉 검사 | `minvex_wardrobe` · [Wardrobe.cpp](../examples/QuickStart/Wardrobe.cpp) / `minvex_fit_review` · [FitReview.cpp](../examples/QuickStart/FitReview.cpp) | [Garment.h](../include/minvex/Garment.h) · [FitReview.h](../include/minvex/FitReview.h) · 검수는 `minvex::fit_review` · `minvex::embedded` | 각각 `--showcase` / `--sizes S L`. 동봉한 의상 사용 |
| 바람과 몸의 움직임에 반응하는 천 | `minvex_cloth` · [Cloth.cpp](../examples/QuickStart/Cloth.cpp) | [Cloth.h](../include/minvex/Cloth.h) · [Scene.h](../include/minvex/Scene.h) | 인자 없이 실행. W로 바람 전환 |
| FBX 인체 동작 재생 | `minvex_human_motion` · [HumanMotion.cpp](../examples/QuickStart/HumanMotion.cpp) | [HumanAnimation.h](../include/minvex/HumanAnimation.h) | `MINVEX_HUMAN_ANIMATION_DIR`에 로컬 FBX 팩 지정 |
| 로봇의 경로·장애물 / 보행 후 착석 | `minvex_factory` · [Factory.cpp](../examples/QuickStart/Factory.cpp) / `minvex_seated_agent` · [SeatedAgent.cpp](../examples/QuickStart/SeatedAgent.cpp) | [Simulation.h](../include/minvex/Simulation.h) · `minvex::simulation` · 착석은 `minvex::fit_review`도 필요 | 공장은 인자 없이 실행. 착석은 아래 [FBX·컴포넌트 조건](#에이전트-착석과-의상-검수) 참조 |
| 야외 지형 만들기·두 점 측량 | `minvex_survey` · [Survey.cpp](../examples/QuickStart/Survey.cpp) | [Terrain.h](../include/minvex/Terrain.h) · [Environment.h](../include/minvex/Environment.h) | 인자 없이 고산 지형, 수치 확인은 `SurveySlope.csv --exercise` |
| 상자 적재·중력 미리보기 | `minvex_load_planning` · [LoadPlanning.cpp](../examples/QuickStart/LoadPlanning.cpp) | [Physics.h](../include/minvex/Physics.h) · `minvex::physics` | `--exercise`. `physics` 컴포넌트 필요 |
| 장면 저장·다른 호스트에서 렌더링 | `minvex_scene_handoff` · [SceneHandoff.cpp](../examples/QuickStart/SceneHandoff.cpp) | [SceneIO.h](../include/minvex/SceneIO.h) · [EmbeddedRenderer.h](../include/minvex/EmbeddedRenderer.h) · `minvex::scene_io` · `minvex::embedded` | `create MODEL DIRECTORY`, `view DIRECTORY_OR_SCENE [FRAMES]`, `capture DIRECTORY_OR_SCENE OUTPUT.ppm` |

소스 루트에서 설비 재생과 피팅 검수의 **빌드 타깃**은 각각 `minvex_robot_replay_viewer`, `minvex_fit_review_viewer`입니다. 실행 파일 이름은 위 표와 같습니다. 기본 큐브는 설치 SDK용 Quick Start 프로젝트에서 빌드합니다. [빌드 위치와 실행 방법](../README.md#설치-sdk로-첫-장면-실행)

## 모듈별 주요 API

| 모듈 / 헤더 | 주요 타입·함수 |
|---|---|
| **ui** · [Ui.h](../include/minvex/Ui.h) | `UiCanvas`, `UiElement`, `UiLayout/UiContainer/UiLayoutBox`, `UiStyle`, `UiTextStyle/UiTextRun`, `UiNumberInput/UiNumberValue`, `UiHistoryState`, `UiInput`, `UiFont`. `Add/Set/Get/SetRuntimeText`, `GetNumberInput/SetNumberInputValue`, `ResolveLayout/SetScroll`, `BeginEdit/CommitEdit/CancelEdit`, `Undo/Redo/History`, `ProcessInput/PollActivations`, `Fonts`, `SetFontDirectory`, `Save/Load`, `Rasterize` |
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

런타임 입력은 동일한 숫자 필드 ID가 있는 동안 유지되며 저장·편집 이력·dirty 상태와 별개입니다. 저장에는 단위·범위·초깃값이 포함되며 로드된 필드는 초깃값에서 시작합니다. UI v3 문서는 v3 reader가 필요합니다. 기존 정적 SDK 소비자는 같은 SDK 패키지의 헤더와 라이브러리를 사용해 다시 빌드합니다.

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

CPU에서 직접 Scene을 사용할 때 `UpdateAnimations(deltaSeconds)`로 시간을 진행함. Viewer에서는 기본 실행 루프가 진행함. Scene 참조를 반환하는 조회는 객체 삭제·모델 교체·문서 편집 뒤 다시 수행함.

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

Editor의 **Hierarchy → + Human**에서 모델을 추가한 뒤 **Inspector → Body measurements → Apply measurements**로 적용합니다. 장면 v21부터 프리셋과 입력 치수를 포함하며 열 때 메시와 리그를 복원합니다. Reader는 v1–v26를 지원합니다. 설치 SDK를 사용하는 C++ 프로젝트는 새 헤더와 라이브러리를 함께 적용해 다시 빌드합니다.

### 인체 애니메이션 팩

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

`Size`의 -1, 0, 1, 2, 3은 S, M, L, XL, XXL에 대응하며 중간값을 허용합니다. 사이즈 단계는 패턴의 그레이딩 비율입니다. `WidthPercent`와 `LengthPercent`는 75–135 범위입니다. 신발의 `ShoeLengthMm`는 230–290mm를 받습니다. **Fit to body**(`FollowBody=true`)는 입력한 체형에 맞춰 패턴을 다시 계산합니다. **Fixed pattern**(`FollowBody=false`)은 내장 의상에서 착용자와 같은 기본 인체 프리셋의 치수를 사용하고, 외부 의상에서 `ReferenceBody` 기준의 소스 패턴을 사용합니다. 상품별로 제작한 메시를 비교하려면 외부 의상과 고정 패턴을 함께 사용합니다. `Size=0`, `WidthPercent=100`, `LengthPercent=100`을 쓰면 추가 그레이딩 없이 배치합니다. 외부 신발은 고정 패턴에서도 `ShoeLengthMm`에 따라 길이 축이 맞춰집니다.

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

외부 의상 GLB를 사용할 때는 **Add garment → Fit imported asset → Pattern**에서 형태가 가까운 패턴을 고르고 가져온 에셋을 선택합니다. C++에서는 같은 패턴을 `GarmentSpec::Style`로 지정하고 `Source`에 원본 모델 핸들을 전달합니다. 한 재질의 정적 삼각형 프리미티브 하나를 사용하며 +Y가 위, +Z가 앞입니다. 소매를 내린 상의와 하의는 원본의 중심과 높이를 정규화하고 단면에서 몸판·소매·가랑이 위치를 추정합니다. 파일 이름을 바꿔도 같은 피팅을 적용합니다.

가져온 의상은 원본 재질의 양면 표시 설정을 따릅니다. 깊게 굽힌 팔꿈치에는 옷감 삼각형의 모서리와 중앙을 검사하고, 인접한 봉제면까지 확인해 관통을 보정합니다. 몸을 앞으로 숙여 앉으면 치마 허리단은 골반의 착용 위치를 따르고 아래 패널은 다리의 자세에 맞춰 변형됩니다. 미리보기에서도 상의 밑단과 하의의 변형된 렌더링 표면 사이에 간격을 확보하도록 보정합니다.

glTF/GLB의 정적 `EXT_texture_webp` 텍스처는 내장 이미지, 데이터 URI 또는 로컬 파일에서 읽습니다. 디코딩한 RGBA 픽셀에는 `ImportSettings`의 이미지 크기와 메모리 한도가 적용됩니다.

`GarmentCatalog()`는 이름, 파일명, 피팅 패턴으로 구성된 기본 제공 GLB 23종의 목록을 반환합니다. 목록의 수명은 프로그램 실행 기간과 같습니다. `FindGarmentSourceDirectory() / entry.Filename`에서 원본을 읽고 `entry.Style`을 지정합니다. 카탈로그의 여러 GLB가 같은 피팅 패턴을 공유할 수 있습니다.

| 외부 메시 | 패턴 | 착용 시 적용되는 동작 |
|---|---|---|
| 반소매 폴로 셔츠 | `CrewNeckTee` | 몸판과 짧은 소매를 분리해 어깨와 위팔에 맞춤 |
| 긴소매 스웨트셔츠 | `Hoodie` | 팔꿈치에서 위팔과 아래팔의 움직임을 혼합 |
| 반바지 | `GymShorts` | 좌우 바짓단을 각 다리에 연결 |
| 긴 바지·조거 | `WideLegJeans` | 좌우 밑단 단면의 중심을 찾아 끝을 막는 얕은 면을 열고 각 다리에 연결 |
| 미니·맥시 스커트 | `PleatedSkirt` | 원본 높이와 상단·밑단 너비로 길이와 퍼짐을 추정하고 무릎 아래에서 정강이 움직임을 반영 |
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
| 품질 | `MakeQualityProfile(Low/Medium/High)`와 `Overrides`로 해상도 비율·MSAA·조명·Shadow·FXAA·HDR·압축·LOD·FPS·On-Demand를 지정함. `SetQuality()`로 적용하고 `GetQuality()`로 요청값·적용값·조정을 확인함 |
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

기본값과 다른 렌즈 설정은 Scene v20에 저장됩니다. 장면을 열면 흔들림과 페이드는 초기 상태로 시작합니다. 기존 정적 SDK 소비자는 헤더와 라이브러리를 함께 교체한 뒤 재빌드합니다. [CinematicCamera.h](../include/minvex/CinematicCamera.h)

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

### 조립·검사 모듈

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

`find_package(Minvex CONFIG REQUIRED COMPONENTS product_configurator)`로 설치 SDK의 선택형 모듈을 가져오고 `minvex::product_configurator`를 연결합니다. `ProductConfigurator`는 기존 Scene의 제품 객체와 `AssetRegistry`에 연결됩니다. 호출자가 Scene과 레지스트리의 수명을 관리하고, 각 호출은 Scene 소유 스레드에서 실행합니다. 모듈이 만든 슬롯과 부착 객체는 Scene의 소유입니다. 다른 제품 모델로 바꾸면 새 구성기를 연결합니다. [ProductConfigurator.h](../include/minvex/ProductConfigurator.h) · [독립 실행 예제](../examples/QuickStart/Product.cpp)

- **카탈로그**는 `MinvexProductCatalog` v1 JSON이며 최대 128 KiB입니다. `model`과 부품 경로는 카탈로그 파일 기준으로 해석합니다. 제품 ID, 기본 모델, 재질 인덱스 하나, 최대 마감 32개와 슬롯 8개, 슬롯별 옵션 16개를 지원합니다. 슬롯은 이름이 고유한 모델 노드를 기준으로 하며, 부착 프레임과 부품 상대 변환은 각각 `position`, XYZW `rotation`, `scale`로 구성합니다. [전시대 카탈로그](../examples/assets/AccessoryStand.mvxcatalog.json)
- **마감**은 재질의 선형 RGB·금속성·거칠기를 바꿉니다. 기존 베이스 텍스처와 알파를 유지합니다. `original`은 구성기를 연결할 때의 재질 상태를 복원합니다.
- **선택과 적용**은 마감 ID와 슬롯별 부품 ID로 구성합니다. 부품을 지정하지 않은 슬롯은 비어 있습니다. `Check()`는 카탈로그의 슬롯과 허용 마감을 검사합니다. 허용 마감 목록을 생략하거나 빈 배열을 지정하면 모든 마감을 허용합니다. `Apply()`는 호환되는 조합의 부품을 처음 사용할 때 읽고 기존 소켓 경로로 붙입니다. 카탈로그 충돌이나 에셋 준비 실패가 발생하면 현재 표시 중인 조합을 유지합니다. 이전에 장착한 옵션은 Scene에 숨은 상태로 남아 선택 시 재사용됩니다.
- **저장과 복원**은 최대 16 KiB의 `MinvexProductSelection` v1 JSON을 사용합니다. 카탈로그 ID, 기본 모델의 내용 식별자, 마감 ID, 슬롯별 부품 ID를 저장합니다. `Load()`는 같은 카탈로그와 기본 모델인지 확인한 뒤 현재 카탈로그의 호환 규칙을 적용합니다.

### 모델 버전 비교

`find_package(Minvex CONFIG REQUIRED COMPONENTS model_comparison)`으로 CPU 비교 모듈을 가져오고 `minvex::model_comparison`을 연결합니다. `CompareModelVersions(before, after, options)`에 가져온 두 `ModelAsset`을 전달합니다. 입력을 읽는 동안 호출자가 두 에셋의 수명과 불변성을 유지합니다. 장면이나 GPU 컨텍스트가 필요하지 않습니다. [ModelComparison.h](../include/minvex/ModelComparison.h) · [독립 비교 앱](../examples/QuickStart/Comparison.cpp)

- **부품 대응**은 버전 간 고유한 노드 계층 경로를 우선합니다. 남은 부품은 고유한 노드 이름으로 대응하며, 이름 없는 노드는 고유한 메시 이름을 사용할 수 있습니다. 남은 후보가 중복되거나 대응에 쓸 이름이 없으면 **Unresolved**로 표시합니다.
- **변경 판정**은 추가·삭제·이동·메시·재질을 반환합니다. 이동은 임포트 좌표의 위치, 회전 또는 스케일 차이를 포함합니다. 위치 허용 오차 기본값은 축당 `0.0001` 모델 단위이며 선형 행렬은 각 성분에 `0.00001 × max(1, |a|, |b|)`를 적용합니다. 모델의 원점과 축이 같은 상태에서 비교합니다.
- **메시·재질**은 LOD0의 정점·인덱스·모프 데이터, 재질 값과 텍스처 픽셀·샘플러를 비교합니다. 테이블을 재배열해도 부품의 이름과 참조하는 데이터 값을 기준으로 비교합니다. 메시의 정점 순서·삼각형 순서 변경은 메시 데이터 변경으로 표시합니다. 애니메이션 클립과 런타임 변형은 별도 비교 대상입니다.
- **결과 행**은 변경 후 부품 순서와 변경 전 전용 부품 순서로 반환됩니다. 각 행은 양쪽 부품 인덱스, 메시 경계, 배치 변환과 조합 가능한 변경 플래그를 가집니다. 미확정 행에는 현재 확인할 수 있는 한쪽 부품의 정보가 들어갑니다.

### 차량 주행 시뮬레이션

차량 모듈은 MuJoCo 4.1.0을 사용하는 선택형 CPU 컴포넌트입니다. `MINVEX_BUILD_VEHICLES=ON`으로 구성하고 `MINVEX_MUJOCO_ROOT`를 지정합니다. 설치한 SDK에서는 같은 MuJoCo 경로를 준 뒤 `find_package(Minvex CONFIG REQUIRED COMPONENTS vehicle)`와 `minvex::vehicle`을 사용합니다. Windows에서는 `mujoco.dll`이 실행 파일과 함께 필요하며, 예제 빌드는 DLL을 복사합니다. Apple Silicon의 설치 경로는 `mujoco.framework`의 상위 디렉터리입니다. [MuJoCo SDK 설치 안내](https://mujoco.readthedocs.io/en/4.1.0/programming/index.html)

- **차량 모델.** `VehicleSimulation::Load(path, layout)`은 `Car` 또는 `Motorcycle` 차체와 지정한 MJCF를 결합합니다. 차체는 `chassis`, 주 노면은 `road`, 선택형 요철은 `bump`입니다. +X가 전방입니다. 자동차 휠 접두사는 `front_left`, `front_right`, `rear_left`, `rear_right`이고 모터사이클은 `front`, `rear`입니다. 각 휠에 `_tire` 지오메트리, `_suspension`과 `_spin` 관절, `_motor` 토크 입력이 필요하고 앞바퀴에는 `_steer` 위치 입력이 더 필요합니다. 예제 MJCF의 입력 범위와 기어비를 차량 제어기가 사용합니다. [자동차 모델](../examples/assets/VehicleCar.xml) · [모터사이클 모델](../examples/assets/VehicleMotorcycle.xml)
- **주행.** `SetControls()`의 구동·조향은 `[-1,1]`, 제동은 `[0,1]`입니다. 자동차 `SetDrive()`의 기본값 `RearWheel`은 뒤 두 바퀴에, `AllWheel`은 네 바퀴에 구동 토크를 나눕니다. 조향은 앞바퀴의 안팎 회전반경에 맞춰 각도를 달리하고, 제동은 모든 바퀴의 회전을 감속합니다. 2륜은 후륜 구동과 선택형 균형 보조를 사용합니다. 균형 보조를 켜면 코드에서 차체에 기울기 제어 토크를 가합니다.
- **서스펜션과 마찰.** 질량·관성, 스프링 강성, 댐핑과 스트로크 한도는 MJCF에 정의합니다. `SetRoadGrip()`은 `road`와 `bump`의 무차원 미끄럼 마찰 계수를 `[0,3]`에서 바꿉니다. 예제는 노면 접촉 우선순위를 높여 노면 계수가 타이어와의 접촉에 적용되도록 합니다. 기본 접촉은 강체 타이어, 쿨롱 마찰, 회전·구름 마찰을 사용합니다. [MuJoCo 접촉 마찰](https://mujoco.readthedocs.io/en/4.1.0/computation/index.html#contact)
- **갱신과 출력.** `Step(ticks)`는 MJCF 시간 간격으로 최대 10,000틱을 진행합니다. 샘플은 2ms 고정 간격입니다. `Chassis()`는 +Y 위쪽 월드 자세와 속도를, `Wheels()`는 각 바퀴의 서스펜션 변위(m), 회전 속도(rad/s), 실제 구동·제동 토크(N·m), 접촉 하중(N)을 반환합니다. 읽기 전용 `World()`에서 표시용 지오메트리 자세를 가져옵니다. 호출자는 한 인스턴스를 한 번에 한 스레드에서 사용합니다. `Reset()`은 배치와 시간을 되돌리고 조작 입력을 초기화합니다. 선택한 구동 모드·노면·균형 설정은 다시 출발할 때도 적용됩니다. [공개 헤더](../include/minvex/VehicleSimulation.h)

### 로봇팔 작업 셀 시뮬레이션

`RobotSimulation`은 MuJoCo 4.1.0의 강체 동역학과 접촉 제약을 사용하는 CPU 모듈입니다. 소스 빌드에서 `MINVEX_BUILD_ROBOTICS=ON`을 켜고 공식 SDK 경로를 `MINVEX_MUJOCO_ROOT`에 지정합니다. 같은 옵션으로 설치한 Minvex의 소비자는 `MINVEX_MUJOCO_ROOT`를 지정한 뒤 `find_package(Minvex CONFIG REQUIRED COMPONENTS robotics)`와 `minvex::robotics`를 사용합니다. Windows에서 사용자 실행 파일에는 MuJoCo의 `mujoco.dll`이 필요합니다. 소스와 설치 Quick Start는 Viewer 옆으로 DLL을 복사합니다. Apple Silicon에서는 공식 배포본의 `mujoco.framework`가 포함된 디렉터리 또는 MuJoCo의 헤더·동적 라이브러리 설치 폴더를 지정합니다. [MuJoCo 네이티브 SDK 안내](https://mujoco.readthedocs.io/en/4.1.0/programming/)

- **모델**은 MuJoCo가 해석하는 MJCF 또는 URDF 파일입니다. 액추에이터, 충돌 프록시, 질량·관성, 마찰 및 관절 한계는 모델에서 정의합니다. 작업 셀 예제는 네 개의 회전 관절, 두 개의 직선 관절, 힘 한도가 있는 위치 액추에이터와 예측 접촉을 사용합니다. 예제의 질량과 구동 파라미터는 시연용입니다. [작업 셀 MJCF](../examples/assets/RobotWorkcell.xml) · [MuJoCo 접촉 계산](https://mujoco.readthedocs.io/en/4.1.0/computation/index.html#speculative-contacts)
- **시뮬레이션**은 인스턴스가 모델과 상태를 소유합니다. 한 인스턴스는 한 번에 한 스레드에서 사용합니다. `SetControl(name, value, input)`은 모델의 액추에이터 입력 하나를 설정합니다. 선언된 입력 범위를 벗어난 값과 유한하지 않은 값은 오류를 반환합니다. `Step(ticks)`는 모델의 고정 간격으로 최대 10,000틱을 진행합니다. 0틱은 위치·접촉 스냅샷을 갱신합니다. `SetMocapPosition()`으로 고정 지그 등 모션 캡처 바디 위치를 지정하고 `Reset()`으로 초기 시각과 상태를 복원합니다.
- **결과**는 `Joint()`에서 회전 관절의 라디안·rad/s·N·m 또는 직선 관절의 미터·m/s·N을 반환합니다. `GeometryPoses()`와 `Contacts()`는 위치를 Minvex의 +Y 위쪽 좌표와 미터로 변환해 소유된 스냅샷을 반환합니다. `Contacts()`에는 두 지오메트리 인덱스, 접점·법선, 부호 있는 분리 거리와 법선력이 들어 있습니다. `Geometries()`의 메타데이터는 시뮬레이터 수명 동안 빌려 쓰며 뷰어는 평면·구·캡슐·원기둥·상자를 그립니다. [공개 헤더](../include/minvex/RobotSimulation.h)
- **오류**는 모델 읽기 실패, 알 수 없는 모델 이름, 명령 범위와 수치 오류를 `Result`로 표현합니다. 적분 중 수치 오류가 발생하면 `Reset()` 후 새 동작을 시작합니다. Win x64 소스와 설치 SDK 검증 기준이며 Apple Silicon 실행은 검증 대상입니다.

### 로봇·설비 상태 재생

`minvex::robot_replay`와 `<minvex/RobotReplay.h>`를 사용합니다. `LoadRobotRecording(path)`는 최대 16 MiB의 `MinvexRobotReplay` v1 JSON을 읽습니다. 관절 채널은 Scene 사용자 키와 모델의 고유한 노드 이름, 기준 로컬 회전축을 지정합니다. 최대 관절 128개, 센서 64개, 샘플 100,000개, 이벤트 4,096개를 지원합니다. 샘플 시간은 0초부터 엄격히 증가하고, 배열은 채널 순서를 따릅니다. [샘플 기록](../examples/assets/RobotArm.mvxreplay.json)

`RobotReplay(scene, recording)`은 Scene 객체에 연결하고 0초를 적용합니다. `Seek(seconds)`는 기록 범위 내로 클램프하고 연속된 각도 샘플을 선형 보간합니다. 각도는 연속적인 도 단위이며, 센서 값은 다음 샘플까지 마지막 값을 유지합니다. `ActiveEvent()`는 현재 시점까지 도달한 마지막 이벤트 인덱스를, `SeekEvent(index)`는 이동한 이벤트의 대상 객체를 반환합니다. 대상이 없는 이벤트는 `NoObject`를 반환합니다. 호출자는 Scene 수명과 실행 루프를 소유하고 Scene 소유 스레드에서 호출합니다. 대상 모델을 교체하면 새 재생기를 연결합니다.

### 의상 피팅 검수

`minvex::fit_review`와 `<minvex/FitReview.h>`의 `ReviewOutfit(scene, garments, toleranceMeters)`는 한 착용자의 서로 다른 의상 1–8개를 검사합니다. 의상별 적용 피팅 조건, 현재 포즈 또는 천 표면의 관통 샘플과 최대 깊이, 의상 쌍마다 교차 수와 표시용 선분을 반환합니다. 기본 인체 표면 허용 오차는 1 mm입니다. `DrawFitReview(review, draw)`는 의상별 깊은 관통 샘플 최대 96개와 교차 선분을 월드 좌표로 그립니다. 호스트는 기존 Standalone·Embedded 디버그 드로우 API로 표시합니다. Scene 조회는 소유 스레드에서 실행합니다.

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

한 장면당 천 16개, 인스턴스당 원본 정점 8,192개, 삼각형 16,384개, 캡슐 16개, 하위 단계당 1–16회 반복을 허용합니다. 입력 월드 좌표는 축별 ±1,000,000m, 중력은 ±1,000m/s², 바람은 ±100m/s입니다. 잘못된 형상·핀·시간·재질과 한도 초과는 `std::invalid_argument`로 보고합니다. 상세 재질 필드와 기본값은 공개 헤더를 참조합니다. [Cloth.h](../include/minvex/Cloth.h)

핸드백은 `Scene::UpdateCloth`의 1/120초 고정 단계에서 중력과 관성에 따라 움직입니다. `HasGarmentDynamics()`는 천이나 핸드백을 갱신할 수 있는지, `IsHandbagHeld(id)`는 손잡이를 실제로 잡고 있는지 반환합니다. 후자는 존재하지 않는 객체에 `std::invalid_argument`를 발생시킵니다. 오른손의 `Index1.R`~`Index3.R`, `Middle1.R`~`Middle3.R`, `Palm.R` 관절에서 파지를 판정합니다. 손을 펴면 가방이 떨어지고, 다시 잡으려면 손잡이 가까이에서 손가락을 굽혀야 합니다. 떨어진 가방의 바닥은 월드 Y=0입니다. 파지와 낙하 속도는 런타임 상태입니다. 가방 몸체와 손잡이는 보이는 천의 정점과 모서리 중점에 접촉하며 양쪽에 질량에 따른 보정을 적용합니다. `ClothUpdateTiming`의 `BagGarmentPairs`, `BagOverlappingPairs`, `BagSamplesConsidered`, `BagNarrowTests`, `BagContacts`, `BagCollisionMs`로 단계별 후보 수와 충돌 처리 시간을 확인할 수 있습니다.

충돌은 이산적으로 계산합니다. 일반 천에는 캡슐·수평 바닥과 현재 소스의 월드 X/Y/Z 축 정렬 박스를, 기본 인체에 착장한 상·하의에는 본을 따르는 캡슐과 자세를 적용한 인체 메시를 사용합니다. 천 시뮬레이션을 사용하는 상의는 착장 순서와 관계없이 같은 착용자의 보이는 하의를 안쪽에 둡니다. 사용자 정의 의상은 `GarmentSpec::Region`으로 상의와 하의를 지정합니다. 앉을 때 상의 밑단은 골반과 허벅지 자세에 맞춰 하의의 변형된 표면을 따릅니다. 하의만 천 시뮬레이션을 끄면 상의는 스키닝된 하의 표면을 따르고, 두 의상 모두 천을 사용하면 기본으로 양방향 충돌을 계산합니다. 같은 부위에 여러 겹을 입힐 때는 안쪽 의상을 먼저 생성한 뒤 바깥 의상의 `ClothEnvironment::CollideWithInnerGarments`를 켭니다. 기본 단방향 모드는 바깥쪽 가동 정점과 안쪽 원단의 직전 스냅샷을 사용합니다. `ShareLayerCorrection`도 켜면 두 의상에 공통으로 실행되는 1/120초 하위 단계에서 양쪽 가동점에 역질량에 따른 보정을 나눕니다. 접촉 후보에는 양쪽 열린 가장자리 중점이 포함됩니다. 바깥을 향하는 면 감기 순서가 필요하며, 기본 와이드진의 허리단은 아래 솔기를 기준으로 움직입니다. 빠른 동작이나 큰 관통에서는 교차가 남을 수 있습니다. 천 자체 충돌, 연속적인 삼각형 대 삼각형 충돌 검출, 임의 삼각형 충돌체는 지원 범위 밖입니다. 의상 레시피가 재생성하는 착장 바인딩 외의 천 환경은 앱에서 다시 설정합니다. [망토 Quick Start](../examples/QuickStart/Cloth.cpp)

`ClothEnvironment::Boxes`에 월드 미터 단위 `Bounds`를 최대 `MaxClothBoxes`(16개)까지 제공합니다. 각 축의 최솟값은 최댓값보다 작고 모든 좌표는 유한하며 ±1,000,000m 범위에 있어야 합니다. 잘못된 박스나 한도 초과는 `std::invalid_argument`를 발생시키며 기존 환경을 유지합니다. 박스 접촉은 가동 천 입자에 두께·마찰을 적용합니다. 시뮬레이션 프록시가 있는 카탈로그 의상은 발행 메시의 인체·겹 의상·박스 접촉도 보정하며, 박스를 통과하는 정점 이동은 들어온 면에서 제한합니다. 자세 가이드와 핀이 고정되고 바람이 없으면 접촉 제약에 따른 진동을 감쇠합니다. 박스 환경은 런타임에서 설정합니다. [Cloth.h](../include/minvex/Cloth.h)

### 지형 격자와 측량

`minvex::assets`의 `TerrainGrid`는 열·행, X·Z 간격(미터), `SurveyPoint` 원점과 행 우선 `double` 표고를 소유합니다. 로컬 +X는 easting, +Z는 northing, +Y는 원점 위의 표고입니다. `MakeTerrainModel()`은 같은 격자를 로컬 float 메시와 불변 표고 스냅샷으로 복사합니다. `Scene::AddModel()`로 배치하고 편집 후 `Scene::SetModel()`로 새 스냅샷을 게시합니다. `Sample()`과 `Contours()`가 메시와 같은 셀 대각선을 사용합니다. `SampleTriangle()`에는 필터링된 지형 적중의 `Triangle`과 `Barycentric`을 전달해 원본 좌표계의 점을 복원합니다. `MeasureSurvey()`는 수평 거리, 부호 있는 표고 차이 및 3차원 직선 거리를 반환합니다.

`LoadTerrainCsv()`는 `easting,northing,elevation` 헤더와 누락·중복 없는 직사각형 정규 격자를 읽습니다. 행 순서는 자유입니다. 최소 easting·northing·elevation을 로컬 원점으로 사용합니다. `LoadTerrainHeightmap()`은 8/16비트 회색조 PNG를 읽어 검정(샘플 값 0)을 로컬 0, 최대 표현값을 `heightRange`에 대응시키고 첫 행을 로컬 Z=0에 놓습니다. 파일당 32 MiB, 격자당 262,144개 표본, 그리드 간격 최소 0.00001m, 로컬 폭·깊이 최대 10,000,000m와 로컬 표고 ±10,000,000m를 지원합니다. 3×3 이상에서 `GenerateMountain()`은 고정 시드로 지정한 최고 높이까지 표고를 재생성하고 `ApplyBrush()`는 Raise/Lower/Smooth를 적용합니다. 등고선 간격은 로컬 표고 원점을 기준으로 하며 최대 65,536개 선분을 반환합니다.

독립 격자는 각각 호출 스레드에서 편집하고 게시한 `ModelHandle`은 읽기 전용으로 사용합니다. 잘못된 수치·레이아웃은 `std::invalid_argument`, 표고 인덱스 범위 초과는 `std::out_of_range`, 등고선 예산 초과는 `std::length_error`입니다. Editor의 **Window → Terrain**은 브러시 드래그를 Undo 한 단계로 묶고, Edit 중에 등고선과 측정 표고를 갱신합니다. Scene은 지형 격자를 v14 이상에 저장하고 기존 v1–v13도 읽습니다. [Terrain.h](../include/minvex/Terrain.h) · [측량 Quick Start](../examples/QuickStart/Survey.cpp)

현재 소스와 이 소스에서 설치한 SDK의 고산 지형을 바로 편집하려면 Editor의 **Open Scene**으로 [AlpineSurvey.mvxscene.json](../examples/assets/AlpineSurvey.mvxscene.json)을 엽니다. 높이·표면·카메라·낮 하늘이 한 파일에 들어 있습니다. 측정 입력과 등고선 표시는 `minvex_survey` 실행 예제에서 제공합니다. 현재 소스의 `minvex_survey --save-scene <경로>`로 시작 장면을 다시 만들 수 있습니다. 이 파일에는 동적 하늘을 읽을 수 있는 Scene v28 이상이 필요합니다. [측량 첫 화면](../examples/QuickStart/reference/alpine-survey.png)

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

### 상자 받침과 중력 미리보기

`find_package(Minvex CONFIG REQUIRED COMPONENTS physics)`와 `minvex::physics`로 CPU 기능을 연결합니다. `MINVEX_BUILD_PHYSICS=OFF`로 이 컴포넌트를 생략할 수 있습니다. `RigidBox`는 중심 위치, 회전 쿼터니언, 로컬 반길이, 질량(kg), 마찰계수, 월드 선속도(m/s)와 각속도(rad/s)를 담습니다. 질량이 0이면 위치와 회전이 고정되고 입력 속도는 시뮬레이션에서 무시됩니다. 양의 질량은 균일 밀도의 상자로 해석합니다.

`StepRigidBoxes()`는 호출당 최대 256개 상자를 0–1초 동안 계산합니다. 0초는 자세를 진행하지 않고 접촉을 조회합니다. 기본 중력은 Y축 아래로 9.80665m/s²이며, 최대 1/240초 간격으로 이산 충돌을 계산합니다. 정적·동적 및 동적·동적 상자의 면·모서리 접촉에서 선운동량과 각운동량을 교환합니다. 쿨롱 마찰계수는 두 상자 계수의 기하평균이며, 충돌의 반발계수는 0입니다. 접촉 데이터는 마지막 하위 단계의 상자 인덱스, 접촉점, 첫 상자에서 두 번째 상자로 향하는 법선과 겹침 깊이를 포함합니다. 고속 또는 매우 얇은 상자의 연속 충돌 검사는 지원 범위 밖입니다.

시뮬레이션 결과는 입력 순서를 유지하는 독립 복사본입니다. 다음 단계에 결과의 `Boxes`를 전달하면 재생을 이어갈 수 있습니다. 렌더링 세션과 관계없이 호출 스레드에서 동기 실행합니다. 잘못된 수치·형상은 `std::invalid_argument`, 상자 수 초과는 `std::length_error`, 결과 좌표·속도가 float 범위를 벗어나면 `std::overflow_error`입니다. 적재 Quick Start는 별도 궤적을 청록색 윤곽으로 재생하며, **Apply result**에서만 최종 위치·회전을 Scene에 게시합니다.

기존 `CheckBoxSupport()`는 축 정렬 상자의 수직 간격, 접촉 면적 비율 및 중심 투영의 접촉 여부를 반환합니다. `PreviewBoxGravity()`는 정지한 축 정렬 상자의 수직 미리보기를 제공합니다. 0–60초와 0–100m/s²를 지원하며, 이동 상자가 시작부터 다른 상자 내부와 겹치면 `std::invalid_argument`를 반환합니다. [Physics.h](../include/minvex/Physics.h) · [적재 Quick Start](../examples/QuickStart/LoadPlanning.cpp)

### 시뮬레이션 에이전트와 경로 탐색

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

Quality v3는 명시적인 `fxaa` 값이나 100%를 넘는 렌더 배율을 저장합니다. Reader는 v1–v3을 지원합니다. [Quality.h](../include/minvex/Quality.h)

네이티브 SDK의 `share/minvex/examples/QuickStart`를 `MINVEX_QUICKSTART_BUILD_EXTRAS=OFF`로 구성하면 `minvex_quickstart`만 빌드합니다. 첫 인자가 없으면 `MakeCube()`로 생성한 메시를 `Scene::AddModel()`로 배치합니다. GLB, glTF, OBJ 또는 FBX 경로를 주면 `Viewer::AddModel()`로 로드합니다. 두 경로 모두 `OnFrame`에서 경과 시간에 따라 회전합니다. [Quick Start 소스](../examples/QuickStart/Main.cpp) · [빌드 명령](../README.md#설치-sdk로-첫-장면-실행)

기본 구성에서는 다음 예제도 빌드합니다.

| 실행 파일 | 통합 기능 |
|---|---|
| `minvex_quickstart_procedural` | `MakeCube()`, 부모·자식 Transform, 입력에 따른 관절 회전과 실시간 텍스트 |
| `minvex_quickstart_skinning` | 두 본과 정점 가중치, **Space** 재생 및 **Shift+Space** 정지 |
| `minvex_quickstart_capture` | Embedded 렌더링, `straight.ppm`·`bent.ppm` 비교 |
| `minvex_fitting` | 숫자 입력, 객체 피킹, 모델 교체와 치수선 갱신. `--exercise --frames 3`으로 입력·교체를 재현 |
| `minvex_wardrobe` | 남녀 M 착장, 달리기·앉기·한 프레임 진행, 기준 재단·자세·천 비교, 인체 및 겹 의상 접촉 검사 |
| `minvex_human_motion` | 기본 남녀와 후디·와이드진, 로컬 FBX 클립 선택·일시정지·다시 재생, Scene 저장 |
| `minvex_wardrobe_capture` | 같은 M 착장의 정면·측면을 PBR·1280×720 PPM으로 저장 |
| `minvex_maintenance` | GLB 부품별 단계 이동·가시성·강조, 모델 교체, 한글 안내 및 부품 목록 |
| `minvex_survey` | CSV 표고 격자, HiDPI 논리 좌표, 원근·직교 피킹, 등고선과 두 점 거리 |
| `minvex_load_planning` | 포인터 캡처, 상자 받침, 팔레트 가장자리에서 기울고 떨어지는 강체 재생과 적용. `physics` 컴포넌트 필요 |

#### 후디와 와이드진 Quick Start

`minvex_wardrobe`는 두 인체를 생성하고 카탈로그 원본 후디와 와이드진을 맞춰 입힙니다. **Cloth**와 3/4 카메라로 시작합니다. 로컬 팩의 **Run**은 `Slow Run`, **Sit**은 `Stand To Sit`을 재생합니다. **Layer collision**을 양방향이나 단방향으로 전환하면 같은 시점까지 재시뮬레이션합니다. **Show pins**는 천의 고정점을, **Show pose weights**는 스키닝 정점의 가장 큰 관절 가중치를 표시합니다. [착장 소스](../examples/QuickStart/Wardrobe.cpp)

**Inspect contact**는 현재 시점을 멈추고 후디·진 순서의 인체 최대 관통 깊이와 옷끼리 교차한 삼각형 쌍의 개수를 보여 줍니다. `--inspect-motion run` 또는 `--inspect-motion sit`은 동작에서 12자세를 샘플링해 같은 수치를 출력합니다. `--benchmark run`과 `--benchmark sit`은 동작 뒤에 `street`(기본값), `sport`, `dress` 중 하나를 받습니다. 예를 들어 `--benchmark sit sport`는 운동복을 입은 두 인체의 상하의 네 벌을 계산합니다. 신발과 소품은 성능 측정에서 제외됩니다. 두 인체 모두 선택한 동작의 클립이 있어야 하며, 없으면 측정을 중단합니다. Low·1280×720, 목표 60 FPS, 기본 정밀 보정으로 프레임마다 1/60초씩 진행합니다. 30프레임 예열 후 120개의 프레임 간격과 천 갱신 시간의 p95, 1/30초 초과 횟수, 자세·천·렌더 제출의 평균 CPU 시간을 출력합니다. 프레임 간격은 새 장면을 그리는 콜백 사이의 시간입니다. 명령 끝에 `--bodies left.glb right.glb`를 추가하면 가져온 인체를 사용합니다.

`minvex_wardrobe --showcase [--bodies left.glb right.glb]`는 왼쪽 남성과 오른쪽 여성 인체의 캐주얼·스포츠·외출복을 비교합니다. 스포츠 착장으로 시작해 두 인체가 함께 걷고 착장이 자동으로 바뀝니다. 착장을 직접 선택하면 자동 전환이 꺼집니다. 걷기·달리기·앉기, 정면·사선·옆면, 일시정지와 1/60초 전진을 선택할 수 있습니다. **관통 확인**은 재생을 멈추고 착용자별 상의·하의에서 인체와의 최대 관통 깊이를 mm로 표시합니다.

`minvex_wardrobe_capture`는 작업 디렉터리에 정면과 측면 PPM을 저장합니다. `--compare`는 고정된 3/4 카메라에서 기준 재단·스키닝·천 물리를 각각 저장합니다. `--catalog`와 `--catalog-t`는 기본 제공 의상 23종의 팔을 내린 모습과 T포즈를 각각 저장하고 관통 검사 결과를 출력합니다. `--catalog-flex`는 팔꿈치를 굽힌 상의를, `--heels`는 하이힐 장면과 발바닥·깔창 사이의 부호 있는 간격을 저장·출력합니다. 각 모드 뒤에 외부 인체 두 개의 경로를 전달할 수 있으며, `--outfit`은 착장 장면 파일도 저장합니다. 정면·측면 PNG는 로컬 **Slow Run** 클립의 첫 자세에 천을 정착시킨 뒤 선형 RGB를 표시용 sRGB로 변환한 결과입니다. 요청한 이름의 클립이 없으면 첫 번째 클립을 사용하고, 클립이 하나도 없으면 기본 자세로 캡처합니다. [정면 기준](../examples/QuickStart/reference/wardrobe-front.png) · [측면 기준](../examples/QuickStart/reference/wardrobe-side.png)

#### GLB 정비 매뉴얼 Quick Start

`minvex_maintenance <assembly.glb> [--replacement <variant.glb>]`는 강체 모델 한 개를 절차의 부품 단위로 나눠 표시합니다. 설치 SDK에는 샘플 `MaintenanceGearbox.glb`와 같은 ID를 다른 노드 순서로 구성한 `MaintenanceGearboxAlt.glb`가 포함됩니다. 두 경로와 `--exercise`를 전달하면 Viewer에서 정·역순 전환, 이동 중 역전, 연속 입력, 모델 교체를 자동으로 재현하고 종료합니다. [실행 명령](../README.md#glb-정비-매뉴얼-실행)

- **부품 ID.** GLB의 렌더링 노드 이름을 애플리케이션의 지속 ID로 사용합니다. 샘플은 `housing`, `cover`, `drive_gear`, `driven_gear`, `bolt_fl`, `bolt_fr`, `bolt_bl`, `bolt_br`를 각각 한 번 요구합니다. 부모 그룹의 이름은 자유입니다. 노드 순서와 메시 이름은 바꿀 수 있습니다. 입력의 누락·중복·추가 렌더링 노드나 강체 계약 위반은 로드 오류로 처리합니다. 부모 변환이 포함된 `ModelPart::Transform`은 TRS로 분해 가능해야 합니다. 자체 제품의 부품 구성이나 좌표계가 다르면 ID 목록, 단계별 상태, 이동 방향과 거리를 제품에 맞춰 정의합니다. [부품 매핑 소스](../examples/QuickStart/MaintenanceModel.h)
- **Scene 연결.** 실행할 때 ID를 `Scene::AddModel()`로 받은 `ObjectId`에 연결합니다. 같은 GLB 메시를 쓰는 노드는 하나의 불변 `ModelHandle`을 공유하며, 이동·숨김·재질 강조는 각 `ObjectId`에 적용합니다. 모델 교체는 새 후보의 모든 부품을 검사한 뒤 `Scene::SetModel()`로 기존 객체에 연결합니다. 같은 단계의 위치·가시성·재질을 새 모델에 다시 적용하고 카메라를 유지합니다.
- **단계 전환.** `UiCanvas::PollActivations()`를 순서대로 읽어 새 목표 단계를 정합니다. 새 움직임은 마지막으로 Scene에 적용한 위치에서 시작해 `ViewerFrameInfo::DeltaTimeSeconds`로 진행합니다. 단계 종료 위치는 GLB 조립 자세를 기준으로 계산하고, 분리된 부품은 목표 위치에 도달할 때 숨깁니다. 이전 단계로 돌아가면 그 위치에서 부품을 다시 표시합니다. [단계 전환 소스](../examples/QuickStart/Maintenance.cpp)
- **한글 레이아웃.** 논리 창 크기를 기준으로 패널 너비와 안내 글자 크기를 조절합니다. 안내문은 `WidthSizing=Fill`과 `HeightSizing=Hug`로 줄 수가 달라질 때 높이를 다시 계산합니다. 샘플은 U+2060 WORD JOINER로 어절 내부의 줄바꿈을 억제하고 공백에서 줄을 나눕니다. 글자 크기와 최소 패널 너비는 가장 긴 어절이 들어가도록 선택합니다. 설명과 부품 목록은 세로 스크롤 영역에 두고 단계 버튼은 패널 하단에 둡니다. [UI 소스](../examples/QuickStart/Maintenance.cpp)

macOS Metal에서 `VSync=false`는 display sync 해제를 요청함. 디스플레이 주사율이 `TargetFps`의 배수이면 Viewer가 디스플레이 링크에 해당 속도를 요청함. 활성 디스플레이 링크에서는 표시 타임스탬프로 프레임을 예약함. 실제 호출 빈도와 표시 FPS는 OS의 디스플레이 정책과 창 가림 상태의 영향을 받음.

Standalone·Editor의 기본 창 아이콘은 실행 파일에 포함되며 별도 이미지 파일이나 실행 디렉터리에 의존하지 않음.

#### Viewer 실행 검사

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

`Viewer::OpenScene(path)`는 호출 스레드에서 장면과 외부 에셋을 검증한 뒤 Viewer의 Scene과 에셋 레지스트리를 함께 교체합니다. 성공하면 저장된 카메라를 사용하고 진행 중인 이전 비동기 가져오기·Hot Reload 작업을 취소합니다. Hot Reload가 켜져 있으면 새 장면의 파일 참조를 감시합니다. 객체 ID는 재할당되므로 `FindObjectByUserKey`로 다시 찾습니다. 파일 기반 모델 인스턴스에는 `Viewer::ReimportModel`을 바로 호출할 수 있으며 같은 에셋을 공유하는 인스턴스에 함께 적용됩니다. 실패하면 기존 장면과 에셋을 유지합니다. `Viewer::SaveScene(path)`는 현재 장면과 열었던 에셋 라이브러리를 SceneIO 형식으로 저장합니다.

Standalone은 Viewer가 에셋 레지스트리를 소유합니다. Embedded 앱은 자신의 `AssetRegistry`로 `LoadScene`을 호출하고 반환된 `SceneArchive::World`를 렌더러에 전달합니다. Editor 앱은 `EditorDocument::Open/Save`로 같은 장면의 에셋 라이브러리와 편집 상태를 관리합니다. UI는 별도 `.mvxui.json` 파일이며 `UiCanvas::Load` 후 키를 조회하고 `SetRuntimeText`와 `PollActivations`에 현재 ID를 사용합니다. Editor에서 `--ui`로 문서를 함께 열거나 UI Designer에서 열 수 있습니다. [장면 교환 Quick Start](../examples/QuickStart/SceneHandoff.cpp)

### 파일 없이 스켈레탈 메시 만들기

`SkinningScene.h`는 정점이 두 본에 연결된 팔 메시를 생성합니다. Scene에 추가하기 전에 `ValidateModel()`로 메시·노드·스킨·클립의 참조와 한도를 확인합니다. 정점 가중치와 역바인드 행렬은 다음 기준으로 작성합니다. [예제 소스](../examples/QuickStart/SkinningScene.h)

| 데이터 | 두 본 예제의 값과 계약 |
|---|---|
| 노드와 스켈레톤 | `ModelAsset::Nodes`와 `SkeletonAsset::Joints`의 인덱스와 부모가 일치합니다. 노드 0은 메시, 노드 1은 위팔 본, 노드 2는 팔꿈치 본입니다. 회전 트랙은 팔꿈치의 노드 ID인 2를 사용합니다. |
| 정점의 본과 가중치 | `Vertex::Joints`의 값은 `SkinAsset::Joints`의 슬롯을 가리킵니다. 예제의 팔레트는 `{1, 2}`입니다. 팔꿈치 중앙의 정점은 슬롯 0·1에 각각 0.5의 가중치를 둡니다. 정점당 최대 4개 슬롯의 가중치 합을 1로 맞추고, 사용하지 않는 슬롯에도 범위 내 인덱스를 둡니다. |
| 역바인드 행렬 | 예제 정점은 모델 공간에 있습니다. 각 슬롯에는 해당 본의 모델 공간 바인드 행렬을 역행렬로 넣습니다. 팔꿈치의 바인드 행렬은 X축으로 1만큼 이동하므로 역바인드는 X축으로 −1만큼 이동합니다. 렌더러는 현재 본의 모델 공간 행렬과 역바인드를 곱해 정점에 적용합니다. |
| 메시 연결과 재생 | 메시 프리미티브에 `HasSkinning`을 설정하고 렌더링하는 `ModelPart`에 메시 노드와 스킨 인덱스를 지정합니다. `PlayAnimation(arm, 0)`은 첫 클립을 재생하고 `StopAnimation(arm)`은 재생을 멈춰 클립의 첫 자세로 돌아갑니다. Viewer는 기본 설정에서 경과 시간에 맞춰 애니메이션을 진행합니다. |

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

`BlendPoses(..., weight, channelMask)`는 노드 수와 같은 `std::span<const PoseChannels>`를 선택적으로 받음. 빈 mask는 전체 채널 선택이며 미선택 채널은 from을 유지함. 결과 채널은 `from | (to & mask)`임. 수동 Pose는 `ApplyPoseOverrides()`로 해당 노드의 전체 TRS를 대체하며 이후 IK가 회전을 조정할 수 있음. `AnimationPlayer::EvaluatePose()`도 같은 evaluator/composer 경로의 최종 local buffer를 반환함.

`ValidatePoseBuffer()`는 실제 Skeleton 서명·정확한 배열 길이·채널 비트·활성 TRS·읽기 전용 노드를 검사함. 누락 채널의 저장 값은 무시함. 불일치·잘못된 시간/weight·비정상 Quaternion/Scale은 `std::invalid_argument`임. 함수는 입력을 수정하거나 보관하지 않으며, immutable 입력을 공유하는 별도 버퍼 평가는 병렬 사용 가능함. Player의 동시 수정/평가는 금지임.

PoseBuffer와 채널 마스크는 평가 중간 결과이며 파일 저장 대상이 아님. 기존 Cross-fade의 live/frozen source·override 순서와 Morph 독립 채널을 유지함. 정적 SDK 소비자는 버전 변경 시 함께 재빌드해야 함.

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

Viewer·EditorDocument도 `PlayBlendTree/SetBlendParameter/SeekBlendTree` Result Facade를 제공함. Editor Animation Controls에서 이름·파라미터·Clip·threshold/좌표 편집과 Apply/Play, 현재 weight·2D 삼각분할 보기를 제공하며 편집은 Undo/Redo 대상임. Scene v13는 최대 1024개 공유 Tree 정의와 독립 phase/파라미터/재생 상태를 저장하며 reader는 v1~v31임. Reimport는 실제 Skeleton/Morph layout과 모든 참조 Clip index/name·Scale 호환성을 검사함.

잘못된 입력/호환성은 low-level API에서 `std::invalid_argument`임. 반환한 handle은 정의의 수명을 유지하며 `Tree()` 참조는 Player/Scene 편집 후 다시 조회함. immutable 정의의 동시 조회·서로 다른 Player 사용은 가능하고 같은 Player의 동시 수정/평가는 금지임. SDK 1.0.0 소비자는 함께 재빌드해야 하며 Pose v1·ImportVersion 6은 유지함.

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

Viewer·EditorDocument에도 같은 제어의 Result Facade를 제공함. Editor는 Clip·Skeleton/현재 base/Clip sample 기준 선택, weight·시간·속도·loop, Joint/Subtree mask, Base/Delta/Final 비교를 제공함. 편집은 Undo/Redo 대상이며 Scene v13는 레이어 reference·mask·재생 상태를 저장하고 reader는 v1~v31임. Reimport는 Skeleton·레이어 Clip index/name·시간과 reference/Scale 호환성을 검사함. Pose v1은 최종 TRS snapshot만 저장함.

공유 Model/Clip은 수정하지 않으며 레이어·기준 Pose·mask는 Player별로 소유함. 상태 참조는 Player/Scene 편집 후 다시 조회하고 같은 Player의 동시 수정/평가는 금지임. weight 0 또는 전체 mask 0인 레이어의 시간 변화는 정적인 base의 On-Demand 이미지를 무효화하지 않음. SDK 1.0.0 소비자는 함께 재빌드해야 하며 ImportVersion 6은 유지함.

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

Editor는 Timeline marker, 추가·삭제·시간·이름·payload 편집, 수집 Seek 선택과 발생 로그를 제공함. marker 편집은 Undo/Redo 대상이며 큐 배출·로그는 문서를 dirty로 만들지 않음. Scene v13는 overlay와 Clip identity를 저장하고 reader는 v1~v31임. 발생 큐·callback·로그는 저장하지 않으며 Undo/Redo는 과거 큐를 재발송하지 않음. Reimport는 overlay Clip identity/duration을 검사함. SDK 1.0.0 소비자는 함께 재빌드해야 하며 Pose v1·ImportVersion 6은 유지함.

### Shared Skeleton / Leader Pose / Socket (SDK 1.0)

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

Scene writer는 기본 v13, 지형 v14, 기본 파티클 v15, 고급 파티클 v16, 사용자 키·메타데이터·알파 블렌딩 override v17, 파티클 충돌 그룹 v18, 발광·오클루전 재질 override v19, 시네마틱 카메라 v20, 기본 인체 모델 v21, 의상 피팅 v22, 스튜디오 조명 v23, 명시적 의상 자세 추종 v24, 지형 표면 v25, 지형 세부 재질 v26, 구형 대기 v27, 동적 하늘 v28, 수면·256픽셀 초과 지형 타일 v29, 밀착 원단 v30, 원피스·후드 망토 v31을 사용함. reader는 v1~v31임. 최대 1024개의 공유 Skeleton 정의와 본·기준 자세·공유 소켓을 저장하고 인스턴스 소켓 override, Leader·Transform 부모·부착 소켓을 복원함. 런타임 ObjectId는 새로 할당하고 모순된 참조·순환·256단계 초과 계층은 거부함. 16 MiB JSON·65536 객체·4096 모델 제한과 Pose v1·ImportVersion 6을 유지함. 파일이 기록한 버전을 지원하는 reader로 열어야 함. 정적 SDK의 헤더와 라이브러리를 함께 교체하고 소비자를 재빌드함.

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

glTF와 GLB는 발광 및 오클루전 재질과 `KHR_materials_emissive_strength`를 가져옴. 맵은 PNG/JPEG와 변환 없는 `TEXCOORD_0`를 사용함. 해당 조건을 충족하지 않는 발광·오클루전 맵은 경고를 기록하고 재질 계수를 사용함. [glTF 재질 명세](https://registry.khronos.org/glTF/specs/2.0/glTF-2.0.html#materials) · [KHR_materials_emissive_strength](https://github.com/KhronosGroup/glTF/blob/main/extensions/2.0/Khronos/KHR_materials_emissive_strength/README.md)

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

`Scene::SetMaterial/ResetMaterial`과 `EditorDocument::SetMaterial/ResetMaterial`도 제공함. SetMaterial은 재질 전체 값을 override하며 ResetMaterial로 원본을 복원함. override가 있는 객체는 개별 draw로 처리함. Document 편집은 Undo/Redo 대상임. Scene은 일반 재질 override를 v13 이상에 저장하며 발광·오클루전 override를 기록할 때 v19를 사용함. 이전 버전에서 저장한 override에는 새 필드의 기본값이 적용됨. 맵은 같은 모델 내부에서 디코딩된 이미지가 있는 텍스처의 인덱스를 참조함. 잘못된 색·강도·인덱스는 재질 검증 오류로 반환함. Reimport 시 override material index/name·texture index 호환성을 검사함. PBR 설정은 Quality writer v2로 저장하며 reader는 v1~v3을 지원함. 정적 SDK 소비자는 헤더와 라이브러리를 함께 교체하고 재빌드해야 함.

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

Mesh당 최대 8개 target이며 `ImportSettings::MaxMorphTargets`로 더 낮출 수 있음. 초과 입력은 ResourceLimit으로 거부하며 자르지 않음. Morph scalar sample도 MaxAnimationSamples에 포함하고 delta는 MaxResourceBytes 예산에 포함함. glTF sparse delta·Mesh/Node 기본값·STEP/LINEAR weight animation, FBX progressive shape의 target별 변환과 지정 bake rate를 지원함. FBX TRS/Morph는 같은 float key 시간표를 사용하고 반올림으로 겹친 key는 끝 값을 보존하며 합침. 원본 double duration은 유지하고 key가 duration을 넘지 않도록 처리함. CUBICSPLINE·geometry cache는 미지원임.

평가 순서는 Clip/Cross-fade/Blend Tree → 수동 weight override → GPU Morph → GPU Skinning임. Morph cross-fade도 live/frozen source·Pause·역재생을 따름. NORMAL/TANGENT를 정규화하고 누락 채널은 base 값을 유지함. GPU는 정점 remap과 일치하는 공유 storage buffer를 사용하며 Morph Mesh의 reduced LOD/instancing은 사용하지 않음. Bounds·Picking/Focus·Culling·Shadow·On-Demand·자원 비용에 변형을 반영함. GPU packed delta 비용은 정점×target×48 bytes임.

Scene v13는 node별 override와 frozen source Morph, layout signature를 저장함. 사용 중인 node/mesh·target 이름/순서·vertex 수·기본값 변경은 Reimport에서 거부함. Pose v1은 Morph를 저장하지 않음. 반환된 override 참조는 Player/Scene 편집 후 다시 조회하며 기존 owner-thread·오류 계약을 따름. `--morph` 렌더링 예제와 `examples/assets/MorphRibbon.gltf`를 제공함.

### 프레임 제어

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

`ExpandQuality`는 비유한 값·범위 초과를 `InvalidArgument`로 반환함. `ResolveQuality`는 `QualityCapabilities::ShadowMapping`을 요구하고 `AllowFallback=true`인 경우만 shadow를 끔. 설정은 값으로 복사하며 Viewer/Embedded/Editor 적용은 기존 owner/graphics thread에서 pass 밖에 호출함. 변경은 On-Demand 이미지를 무효화함. Quality writer v2는 PCSS 키를 저장하고 reader는 v1~v3임. v1에 없는 값은 기본값이며 정적 SDK 소비자는 공개 구조체 변경 시 함께 재빌드해야 함.

### Python Binding

`import minvex as mvx`로 기존 C++ 엔진을 사용함. CPython 3.12·Windows/macOS 대상이며 `MINVEX_BUILD_PYTHON=ON`일 때만 pybind11을 요구함. GPU resource handle·Shader·Embedded Host는 Python에 노출하지 않음. 기본 C++ 구성은 Python 의존성이 없음.

```sh
python -m pip wheel . --wheel-dir out/wheels
python -m pip install --force-reinstall out/wheels/minvex-1.4.2-cp312-cp312-win_amd64.whl
python python/examples/viewer.py examples/assets/MorphRibbon.gltf --frames 60
```

루트 `pyproject.toml`의 scikit-build-core 빌드이며 CMake·C++20 도구와 플랫폼 SDK가 필요함. Windows는 x64 MSVC 런타임을 사용함. macOS wheel 파일명은 빌드 환경에 따름. 기본 wheel은 `MINVEX_BUILD_RENDERER=ON`으로 구성함. `python -m pip wheel . --wheel-dir out/wheels-cpu -C cmake.define.MINVEX_BUILD_RENDERER=OFF`로 CPU-only wheel을 만들 수 있으며 이 구성의 `run()`은 `UnsupportedFeature`임. Native/CPU wheel의 버전과 파일명은 같으므로 출력 폴더를 구분하고, 같은 환경에 교체 설치할 때는 `--force-reinstall`을 사용함. PyPI 공개 설치를 전제로 하지 않으며 위 명령은 로컬 wheel 생성·설치임.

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

아래 명령을 Minvex 소스 루트에서 실행하면 네이티브 Quick Start의 `ProceduralScene.h`를 브라우저에서 재사용합니다. `http://localhost:8000/procedural.html`에서 관절을 돌릴 수 있습니다. 배포하려면 Web 컴포넌트를 설치한 뒤 `Web.html`을 설치된 `web` 폴더에 `procedural.html`로 복사합니다.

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
| **Model / Animation** | `ModelHandle`은 immutable Asset의 강한 공유 참조. Player마다 시간·Pose·blend·Tree 파라미터/phase·Additive 상태를 독립 보유하며 동시 수정/평가 금지 |
| **Scene / EditorDocument** | 단일 호출 스레드 사용. Object 삭제·Scene 교체 후 기존 참조 사용 금지. Document 편집은 실패 시에도 snapshot 복원이 가능하므로 원소 참조를 다시 조회 |
| **Viewer** | 생성한 owner thread에서 사용. macOS Run은 main thread. `RequestClose()`·`IsRunning()`만 thread-safe. 프로세스당 Standalone Run 세션 1회 |
| **EmbeddedRenderer** | 생성·사용·Shutdown·파괴를 같은 render thread에서 수행. `IsInitialized()`만 thread-safe. Host 자원은 borrowed이며 사용 중 수명 보장 필요 |
| **그래픽 세션** | 프로세스당 활성 세션 하나. Standalone·Embedded·Editor를 동시에 초기화하지 않음 |
| **AssetLoader** | `Submit/Poll/Cancel/Forget`은 thread-safe. worker는 CPU Import만 수행하며 Scene 반영은 owner thread에서 명시적으로 처리. Cancel은 실행 중 파서를 강제 중단하지 않음 |

## 오류 처리

[Result.h](../include/minvex/Result.h)의 `Result<T>`는 성공 시 `Value()`, 실패 시 `Error()`로 조회함. `Error`는 `Code`, `Message`, `Hint`, `SourcePath`를 제공함. 실패한 Result의 Value 또는 성공한 Result의 Error 접근은 `std::logic_error`임.

lvalue Result의 `Value()`는 보관된 값의 mutable/const 참조임. rvalue Result의 `Value()`는 소유하는 값을 move하며 const rvalue는 copy함. 따라서 임시 Result가 사라져도 꺼낸 값 자체의 수명은 유지됨. const rvalue에서 꺼내려면 T가 copy 가능해야 함. `Error()`도 rvalue에서 값으로 꺼냄.

| 오류 | 의미 |
|---|---|
| `InvalidArgument` · `InvalidHandle` · `InvalidData` | 잘못된 인수·핸들·파일/데이터 |
| `InvalidState` · `WrongThread` | 호출 순서·수명·owner thread 위반 |
| `AssetLoad` · `SceneIo` · `QualityIo` · `TelemetryIo` | Import 또는 파일 입출력 실패 |
| `UnsupportedFeature` · `InsufficientResource` | 미지원 기능 또는 리소스 부족 |
| `GraphicsInitialization` · `Rendering` · `CallbackFailure` | 그래픽 초기화·렌더링·callback 실패 |

Facade·IO는 Result를 사용하고, low-level Asset/Scene/Animation API는 `ImportError`·`std::invalid_argument` 등의 예외를 던질 수 있음. 표준 할당 실패까지 항상 Result로 변환하는 계약은 아니므로 애플리케이션 경계에서 처리함.

## 저장 형식과 호환성

| 항목 | 현재 규칙 |
|---|---|
| **Scene** | writer v13(지형 v14, 기본 파티클 v15, 고급 파티클 v16, 사용자 데이터·알파 블렌딩 override v17, 파티클 충돌 그룹 v18, 발광·오클루전 재질 override v19, 시네마틱 카메라 v20, 기본 인체 모델 v21, 의상 피팅 v22, 스튜디오 조명 v23, 명시적 의상 자세 추종 v24, 지형 표면 v25, 지형 세부 재질 v26, 구형 대기 v27, 동적 하늘 v28, 수면·256픽셀 초과 지형 타일 v29, 밀착 원단 v30, 원피스·후드 망토 v31) / reader v1~v31. 외부 모델 참조·계층·카메라·조명·Pose·Clip/Cross-fade·Blend Tree·Additive·Event overlay·재질/Morph override·Shared Skeleton·Leader Pose·Socket·파티클 효과와 시드·사용자 데이터 저장. 로드 시 runtime ID 재매핑 |
| **Pose / Quality / Import** | Pose v1, Quality writer v2(독립 FXAA·슈퍼샘플링 v3) / reader v1~v3, ImportVersion 6. Pose는 skeleton signature 호환 필요 |
| **Quality** | 시작 프로파일은 `MakeDefaultQualityProfile()`이며 장치 대체를 허용합니다. 개별 Low·Medium·High 프리셋과 사용자 `QualityProfile`은 `AllowFallback=false`에서 시작합니다. Overrides가 있으면 Custom으로 표시합니다. |
| **SDK** | 정적 라이브러리. 소비자는 같은 architecture·compiler/toolset·configuration·C++ runtime을 사용함. MSVC로 빌드한 패키지는 ZIP 이름과 manifest의 `msvcToolset`에 컴파일러 `major.minor`를 표시하며 C++ 소비자의 컴파일러 ID와 `major.minor`를 `find_package`에서 검사함. 전체 컴파일러 버전은 `compiler`와 CMake의 `Minvex_COMPILER`에 기록함 |

각 Scene 버전을 열려면 해당 버전 이상을 지원하는 reader가 필요합니다. Scene/Pose/Quality 저장은 임시 파일 작성 후 교체합니다. 지형 격자는 Scene에 포함하며 일반 모델은 외부 파일을 참조합니다. Undo 이력·UI 상태·Telemetry는 Scene에 저장하지 않음.

Scene의 모델·텍스처 디렉터리 상대 참조는 실제 부모 디렉터리를 기준으로 계산함. macOS의 `/var` → `/private/var` 같은 디렉터리 링크나 Windows junction을 통해 저장·로드해도 같은 리소스를 가리키며, 프로젝트를 함께 옮길 수 있음.

## 라이선스와 배포 고지

Minvex 자체 코드는 Apache-2.0을 적용함. SDK 설치 접두사 최상위의 `LICENSE`·`NOTICE`, Python wheel의 라이선스 메타데이터·파일, Web 설치 폴더의 `LICENSE`·`NOTICE`를 제공함. 외부 의존성과 외부 자산은 원래의 라이선스를 유지하며 이 선택으로 다시 라이선스하지 않음. 의존성별 원문과 `versions.json` 고지를 함께 확인함.

## 지원 범위

이 문서는 현재 소스의 공개 SDK API를 설명합니다. 플랫폼별 실행 요구사항은 [README](../README.md#실행-요구사항)를 참고합니다.

CPU-only 구성의 native 초기화·실행은 `UnsupportedFeature`를 반환함.

Python wheel은 기본 renderer ON이며 CPU-only wheel은 `MINVEX_BUILD_RENDERER=OFF`로 구성함. Web은 Skin당 48 Joint·CPU Morph와 LDR 출력을 사용하며 Shadow/PCSS·HDR·BC3를 제공하지 않음. Asset Import는 문서화된 subset과 진단 경고를 따름. 메시 조명의 지원 범위는 직접광과 전역 Ambient임.
