# Minvex

**Minvex는 기존 애플리케이션에 3D 시각화와 시뮬레이션을 더하는 경량 C++20 SDK입니다.** 앱의 창과 실행 루프를 그대로 유지하면서 필요한 모듈만 연결하세요. 같은 장면을 독립 뷰어에서 열고 Editor에서 편집할 수 있습니다.

[SDK 배포 목록](https://github.com/goyoungchun/Minvex/releases) · [첫 실행](#설치-sdk로-첫-장면-실행) · [소스 빌드](#소스에서-빌드-및-실행) · [C++ API](docs/API.md) · [예제 찾기](docs/API.md#작업별-예제-찾기)

| [제품 분해](examples/QuickStart/CameraScene.h) | [로봇 작업대](examples/QuickStart/ProceduralScene.h) | [의상 피팅](docs/API.md#의상-피팅-검수) | [지형 측량](docs/API.md#지형-격자와-측량) |
|---|---|---|---|
| ![카메라와 렌즈](examples/QuickStart/reference/studio-camera.png) | ![로봇의 부품 이송](examples/QuickStart/reference/studio-robot.png) | ![앉은 자세의 의상 검수](examples/QuickStart/reference/fit-sit.png) | ![고산 지형](examples/QuickStart/reference/alpine-survey.png) |

## 제공 기능

| 작업 | 주요 기능 |
|---|---|
| [장면 구성과 편집](docs/API.md#editor-문서-통합) | 모델 배치, 부품 선택·이동, 재질·조명 편집, 장면 저장과 복원 |
| [렌더링과 애니메이션](docs/API.md#모듈별-주요-api) | PBR 재질, 그림자, 환경광, 스켈레탈 애니메이션, 포즈 제어, 천·파티클 시뮬레이션 |
| [데이터 시각화](docs/API.md#데이터-시각화) | [실시간 그래프](docs/API.md#실시간-그래프), 센서 값으로 객체 상태 변경, 시간대별 기록 재생, 점군·히트맵·복셀 단면 표시 |
| [형상 생성](docs/API.md#절차적-형상)과 [공간 데이터](docs/API.md#건축과-지도) | 치수·단면·경로로 부품 생성, GeoJSON 기반 건물·지형지물 배치 |
| [시뮬레이션](docs/API.md#교차로와-온도장) | 군중 경로 탐색, 보행 신호와 셔틀 승하차, MuJoCo 기반 [로봇·차량 동역학](docs/API.md#로봇차량의상-어댑터) |
| [장면 검증](docs/API.md#장면-설계와-검증) | 동작 전후 PNG 비교, 측정값과 허용 범위 대조, 프레임 시간·메모리 사용량 기록 |

## 제품 사양

| 항목 | 사양 |
|---|---|
| [C++ 통합](docs/API.md#sdk-연결) | Minvex 2.2.3 · C++20 · CMake 패키지 `Minvex` · 네임스페이스 `lv` |
| 실행 방식 | 독립 창 `minvex::viewer` · 앱 내부 렌더링 `minvex::embedded` · GPU 없이 모델을 검사하고 장면을 저장하는 CPU 전용 SDK |
| 모델 입력 | [glTF·GLB·OBJ·FBX](docs/API.md#asset-로딩과-scene-구성) · IFC·STEP·IGES는 [오프라인 변환](docs/API.md#ifc와-cad-변환) 필요 |
| [플러그인](docs/API.md#정적-플러그인과-데이터-연결) | C++ 정적 링크와 콜백 등록 · [Editor·Python·Web](docs/API.md#editor와-python-및-web에서-플러그인-사용)에서 JSON 데이터 재생과 이벤트 동작 지원 |
| [프로젝트 구성](docs/API.md#같은-앱에서-프로젝트-전환) | C++ 앱에서 등록한 장면·모듈 전환, 단위 변환, 만료 판정과 경고 이벤트 |
| [스마트 정류장](docs/API.md#스마트-정류장과-온도-입력) | 네이티브 예제에서 온도 기록 재생, 파일을 통한 실시간 입력과 네 가지 외형 비교. Linux 센서 수집 예제는 별도 실행합니다. |
| [품질과 프레임](docs/API.md#프레임-제어) | Low · Medium · High. C++ 뷰어 예제의 기본 목표는 **60 FPS**이며 실제 속도는 장면과 장치에 따라 달라집니다. |

## 실행 요구사항

네이티브 SDK는 Windows x64와 macOS Apple Silicon arm64의 동시 공식 지원을 목표로 합니다.

| 환경 | 요구사항과 지원 범위 |
|---|---|
| Windows x64 | Direct3D 11 Feature Level 11_0 이상. 네이티브 뷰어와 Editor 실행 확인 |
| macOS 14 이상 | Apple Silicon arm64 · Metal. 실기기 성능 미검증. Intel Mac은 현재 지원 범위에서 제외 |
| [Python](docs/API.md#python-binding) | CPython 3.12 · 그래픽 포함 또는 CPU 전용 모듈 |
| [Web](docs/API.md#webassembly-binding) | WebAssembly·WebGL2 브라우저. [웹 뷰어](docs/API.md#지원-범위)는 LDR 출력을 지원하며 HDR과 그림자는 제외 |

대표 장면의 성능 검증 목표는 **Low 품질에서 1280×720, 30 FPS**입니다. Windows 최소 버전과 최소 CPU·GPU·메모리 사양은 미확정입니다.

## 설치 SDK로 첫 장면 실행

이 버전의 플러그인 예제에는 **Minvex 2.2.3 이상**과 `MINVEX_BUILD_PLUGINS=ON`이 필요합니다. 2.1에서 정적 플러그인을 도입했고 2.2에서 프로젝트 프로필, 신호와 규칙을 추가했습니다. 배포 목록에 사용 환경에 맞는 버전이 없으면 [소스에서 빌드](#소스에서-빌드-및-실행)하세요.

네이티브 Release SDK의 압축을 풀고 `bin/minvex_quickstart`(Windows는 `.exe`)를 실행하세요. 카메라 장면에서 `E`로 렌즈를 분해·조립하고 `Space`로 회전을 멈추거나 다시 시작합니다. 다른 모델을 열려면 실행 파일 뒤에 파일 경로를 붙이세요.

온도 입력으로 장면을 제어하려면 `bin/minvex_smart_stop --look D`를 실행하세요. 동봉된 기록을 재생하며 30°C부터 전광판 위에 `! HIGH`가 나타납니다. [외부 센서 연결과 외형 전환](docs/API.md#스마트-정류장과-온도-입력)

실행 파일이 없으면 [설치 SDK에서 직접 빌드](docs/API.md#설치-sdk로-첫-장면-빌드)하세요. 배포본에 포함된 모듈은 `share/minvex/sdk-manifest.json`에서 확인할 수 있습니다.

## 소스에서 빌드 및 실행

저장소 루트에서 CMake 3.24 이상과 Ninja를 사용합니다. 첫 구성 시 외부 의존성을 내려받습니다.

**Windows · Visual Studio의 x64 Developer PowerShell**

```powershell
cmake --preset windows-release
cmake --build --preset windows-release --target minvex_quickstart
./out/build/windows-release/bin/minvex_quickstart.exe
```

**macOS Apple Silicon · Xcode Command Line Tools**

```sh
cmake --preset macos-release
cmake --build --preset macos-release --target minvex_quickstart
./out/build/macos-release/bin/minvex_quickstart
```

**실시간 그래프**를 보려면 이 소스에서 빌드한 `minvex_quickstart`에서 `G`를 누르거나 `minvex_standalone --graph`를 실행하세요. 오른쪽 위에 프레임 제출 간격(ms)이 표시됩니다. 온도를 보려면 `minvex_smart_stop`을 실행하세요.

그래프 아래 버튼이나 `T`로 영역·곡선·채운 곡선·계단·막대·점·직선을 전환합니다. 기본 화면에서 `T`를 한 번 누르면 **Curve**, 두 번 누르면 곡선 아래를 채우는 **Curve+**가 됩니다. 곡선에서는 `S`로 휘어지는 정도를 조절할 수 있습니다.

`W`로 시간 범위, `A`로 이동평균, `P`로 색상 테마를 바꿉니다. 프레임 간격을 자세히 보려면 기본 화면에서 `W`를 세 번 눌러 최근 0.5초를 확대하세요. C++에서는 한 패널에 최대 네 신호를 겹쳐 표시할 수 있습니다. [그래프 설정과 자체 데이터 연결](docs/API.md#실시간-그래프) · [실시간 센서 입력](docs/API.md#스마트-정류장과-온도-입력)

장면을 편집하려면 빌드 타깃과 실행 파일을 `minvex_editor`로 바꾸세요. `File → New Project...`에서 [예시 프로젝트](docs/API.md#예시-프로젝트로-시작하기)를 만들고 `Window → Plugins`에서 데이터와 이벤트 설정을 편집합니다. 프로젝트 안에 JSON을 저장하고 `Save project plugin settings`를 누르면 다음에 장면을 열 때 모듈 ID, 활성 여부와 파일 경로를 복원합니다.

[SDK 설치](docs/API.md#소스에서-sdk-설치와-테스트) · [장면 검사기](docs/API.md#검사-실행과-확장) · [AI 스킬](docs/API.md#ai-스킬)

## 라이선스

Minvex 코드는 [Apache-2.0](LICENSE)을 따릅니다. [NOTICE](NOTICE)와 함께 배포하세요. 외부 의존성과 자산은 각각의 라이선스를 따르며 설치 SDK의 `share/minvex/licenses`에 고지가 있습니다.
