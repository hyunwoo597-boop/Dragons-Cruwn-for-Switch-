# 인수인계: PS4NX 오딘스피어 레이브스라시르 스위치 포팅

다음 작업자(사람 또는 AI)가 바로 이어서 개선할 수 있게 정리한 문서입니다.
기준 시점은 2026-12-21, 빌드는 **ps4nx-odin-39**입니다.

---

## 1. 한눈에 보기

| 항목 | 내용 |
|---|---|
| 게임 | Odin Sphere Leifthrasir, PS4 아시아판 **CUSA03873** 01.00 (한국어: PS4 언어 9) |
| 방식 | PS4 런타임(PS4NX)이 x86-64 eboot를 스위치에서 실행하고, 그래픽은 shadPS4 기반 OpenGL ES 백엔드로 처리 |
| 소스 | 비공개 `hyunwoo597-boop/test`의 **`ps4nx-odin-sphere-compat`** 브랜치 (원본) |
| 빌드 | 공개 `hyunwoo597-boop/Dragons-Cruwn-for-Switch-`의 같은 이름 브랜치에 푸시하면 GitHub Actions가 빌드 |
| 설치 위치 | `atmosphere/contents/<타이틀ID>/exefs/main` (설치기 기본값 `01C9940001E42000`) |
| 게임 데이터 폴더 | `sdmc:/switch/ps4nx/CUSA03873/` (user, logs, cache/texhalf) |
| 드래곤즈 크라운 | 같은 런타임을 씀. **오딘 작업이 드래곤즈 크라운 동작을 바꾸면 안 됨** (아래 4장) |

---

## 2. 빌드·배포 흐름 (중요)

1. 원본 저장소 `test`의 GitHub Actions는 **결제 문제로 막혀 있음**(시작 4초 만에 실패). 그래서 `test`에는 기록용으로만 푸시합니다.
2. 실제 빌드는 공개 저장소에서 합니다. `test`의 shallow 클론에서는 히스토리를 그대로 못 올리니, **트리만 담은 커밋**을 새로 만들어 올립니다.
   ```sh
   git remote add pub https://github.com/hyunwoo597-boop/dragons-cruwn-for-switch-
   P=$(git ls-remote pub ps4nx-odin-sphere-compat | cut -f1)
   git fetch --depth 1 pub ps4nx-odin-sphere-compat
   C=$(git -c user.name=hyunwoo597-boop -c user.email=hyunwoo597@gmail.com commit-tree HEAD^{tree} -p $P -m "메시지")
   git push pub $C:refs/heads/ps4nx-odin-sphere-compat
   ```
3. 워크플로 `.github/workflows/switch-nro.yml`이 빌드합니다(약 4~10분, ccache 사용).
   - 릴리스 태그 `ps4nx-odin-<run_number>`가 만들어지고, 다음 파일이 올라갑니다.
     - `PS4NX_Odin_test_main.zip`: `exefs/main`만 들어 있음 (사용자에게는 보통 이것만 보냄)
     - `ps4nx_runtime.nro`
     - `PS4NX_installer.zip`: 스위치 설치기 NRO
     - `PS4NX_Odin_Android.apk`
   - 같은 워크플로가 **`odin-update` 브랜치**에 `main`과 `version.txt`를 강제 푸시합니다. 게임 안 "업데이트 확인"이 여기서 받아 갑니다.
   - APK 잡은 Maven 429로 가끔 실패합니다. `rerun-failed-jobs`로 다시 돌리면 됩니다.
4. **커밋 규칙**: 작성자는 `hyunwoo597-boop`으로 합니다. Claude 공동 작성자(Co-Authored-By)나 세션 링크는 넣지 마세요(사용자 요청).
5. 사용자에게 고친 걸 보낼 때는 **바뀐 파일만** 보냅니다. 보통 `PS4NX_Odin_test_main.zip` 하나이고, 설치 단계가 바뀐 경우에만 설치기도 보냅니다.
6. 사용자는 PC가 없습니다. 안드로이드 폰(Termux)과 스위치만 있어요. 테스트는 사용자와 테스터가 실기로 합니다.

---

## 3. 지금까지 한 일 (커밋 순)

| 영역 | 내용 | 주요 파일 |
|---|---|---|
| 타이틀 구분 | `DCP_GPU_FEATURE_DCP_TITLE`(1<<5): known_build일 때만 켜짐. 런타임 곳곳에서 `GenericTitle()` / `DcpSettings::DcpTitle`로 오딘(=DCP 아님)을 구분 | `src/dcpgpu.h`, `gpu/shim/dcp_settings.h`, `src/loader.c` |
| L3+R3 메뉴 | 오딘 전용 구성. 탭: 트로피 / 설정 / 시스템. 설정: 프레임 카운터, 큰 텍스처, 버튼 배치, 진동, 컨트롤러 그림. 시스템: 로그 기록, 부스터, 큰 텍스처 미리 만들기, 업데이트 확인, 재시작, 언어. 설정 탭은 섹션이 하나라 탭 바를 숨김 | `gpu/shim/dcp_options_menu.cpp` `RowsOf()` 맨 앞 `if (GenericTitle())` 블록 |
| 메뉴 배경 | 금색 틀 가운데만 잘라 쓰고, 양옆 DCP 캐릭터는 제거. 바깥에는 게임 `sce_sys/pic1.png`를 어둡게 깔음 | `DrawIllustratedMenu`, `GameBackdropTexture()` |
| 트로피 | DCP 고정 표 대신 게임 TRP의 이름·등급 사용, 획득 알림도 같음 | `LocalTrophyInfo()` |
| 첫 화면 | DCP 스플래시를 쓰지 않음. 게임 폴더 `splash.*`, 없으면 `sce_sys/pic1.png`(pic0) | `gl_presenter.cpp` `LoadSplash` |
| 설치기 | 이름 PS4NX, 원래 아이콘, 배경 없음. 다른 게임에는 DCP 스플래시를 넣지 않음. −버튼 = 디스코드 QR(`discord.gg/p5gKGcvuP`), 안내 문구 | `installer/source/main.c`, `discord_qr.h`, `lang.c`, `convert.c` |
| 버튼 그림 | 한국어 묶음 `Odin2_OR_KO.CPK`의 `Interface.ftx`, `Odin2_RE_KO.CPK`의 `GUI/HD_Interface.ftx`(둘 다 같은 BC3 아틀라스, `HD_Interface_arranged021` 512×256)에 스위치 글리프를 그림. ✕→B, ○→A, □→Y, △→X, OPTIONS/START→+, SELECT/SHARE/TOUCHPAD→−, PS→HOME. 설치기에는 `CUSA03873.pxcpk`/`.manual.pxcpk`로 들어가고, 런타임 토글은 패치 인덱스 2·3 | `scripts/prompts/draw_odin_switch.py`, `bc3.py`, `installer/romfs/prompts/`, `src/nx/nx_prompts.c`, `CMakeLists.txt` |
| 큰 텍스처 (BC3) | 오딘의 4096 아틀라스는 BC3. BC3 코덱(`DecodeBc3Block`/`EncodeBc3Block`)을 추가하고 절반 해상도 캐시를 지원. 캐시 키는 BC3일 때 솔트를 다르게 함. FTX0 섹션은 헤더 크기로 순회. 설치기 준비와 게임 안 "미리 만들기"(게임 폴더의 모든 .CPK)도 지원. DCP는 BC7만 유지 | `launcher/game_texture.cpp`, `src/texhalf_codec.h`, `gl_texture_cache.cpp`, `installer/source/texprep*.c*`, `src/texhalf_prebuild.cpp` |
| 업데이트 | 태그가 `ps4nx-odin-N`이면 `odin-update` 브랜치에서 받아 **실행 중인 타이틀 ID 폴더**에만 씀. 테스터 기기에서 동작 확인됨 | `src/net/self_update.cpp`, 워크플로 |
| 로그 | 오딘은 로그가 항상 켜짐. 로그 전송 페이지 제목과 파일명을 오딘으로 표시. 600프레임마다 `Prof:`(fps, draw, present, cs)와 `CPU:`(가장 바쁜 스레드 10개)를 기록 | `src/log_share.c`, `gl_texture_cache.cpp` |
| 경고 화면 | 인덱스 사각형 목록(indexed RectList)을 DCP가 아닌 게임에서 테이블 경로로 그림(`IndexedRectTables()`) | `gl_rasterizer.cpp/.h` |
| Termux 도구 | PKG의 파일과 CPK 목록 덤프, 파일 꺼내기(`--extract`) | `tools/termux_dump/ps4nx_dump.c` (전체 묶음은 설치기 소스 일부 + `run.sh`/`button.sh`) |

---

## 4. 지켜야 할 것

- 드래곤즈 크라운(CUSA10209/07001/10454/10487) 동작은 바꾸지 않기. 새 기능은 `GenericTitle()`이나 `!DcpTitle`로 감싸서 오딘에만 적용.
- 한 플랫폼판을 고칠 때 다른 판(3DS 등)은 건드리지 않기.
- 게임 안 설정 설명글은 **짧게** 쓰기. 오딘 전용 짧은 문구는 `Help()`에서 분기하고, 번역은 `launcher/localization/ko_ui_text.cpp`·`ja_ui_text.cpp`에 넣기(탭으로 구분).
- 실기 확인 전에는 "된다"고 말하지 않기. 사용자에게는 무엇을 확인하면 되는지 알려 주기.

---

## 5. 남은 문제와 단서

### 5.1 성능 (가장 중요): 무거운 장면에서 15~30fps
- 테스터 로그(빌드 26, 66분): 중간값 약 30fps, 무거운 구간 15~20fps. 휴대 모드(GPU 460MHz)가 독 모드(768MHz)보다 꼭 느리지는 않았음.
- 빌드 38 `Prof:` 결과: draw 1.6~3.5ms, present 0.8~2ms, cs 0.02ms. **GPU 스레드는 한가함 → 병목은 게임 CPU 쪽.**
- **빌드 39 로그의 `CPU:` 줄을 아직 못 봄.** 다음 작업자의 첫 일은 이 로그를 받아 어느 스레드가 100% 근처인지 확인하는 것.
  - 오딘 스레드: `RenderDLThread`, `RenderDLThreadLocal[0..11]`(12개), `main`, CRI FS/Audio, 짧게 생겼다 사라지는 `guest`(prio 700, 초당 0.2개라 무시해도 됨).
  - 코어 배치·우선순위 조정은 nx.ini `DCP_NX_<key>=prio[:core]`와 `nx_platform_thread_setup`(Sched 로그)을 참고.

### 5.2 720p: 보류 (효과가 작을 것)
- 시도: eboot의 렌더 타깃 생성 1920×1080 5곳 + 뷰포트 2곳(이미지 오프셋 0x6aa6d8~0x6acca7, 14개 imm)을 1280×720으로 바꿈 → **화면이 오른쪽 아래로 밀려 잘리고 가로 줄이 생겨서 되돌림**(빌드 29).
- 분석 메모:
  - VideoOut 버퍼 크기는 첫 렌더 타깃 디스크립터를 따라감(0x6aa8c0 근처의 sceVideoOutSetBufferAttribute 호출).
  - 2D는 0~1920 가상 좌표의 정사영(float 1920/1080 참조 0x648519, 0x5d99d1 등)이라 그대로 둬도 됨.
  - 실제 픽셀 뷰포트·스시저를 정하는 다른 경로가 남아 있음(미발견).
- 위 5.1에서 CPU가 병목으로 확인되면 우선순위를 낮게 둘 것.

### 5.3 경고 화면 가로 줄 (몇 초, 외형만)
- 37번에서 indexed RectList 경고는 사라졌는데 줄은 그대로임.
- 다음 용의자는 매 프레임 1회 실행되는 계산 셰이더 `0x23e94b0b`가 `skipped`되는 것(런타임 GL 경로에는 범용 compute가 없고, `TryKnownCompute`의 DCP용만 CPU로 흉내 냄). 이게 이 화면 그림에 쓰이는지 확인이 필요함.
- 방법: 래스터라이저 트레이스 파일(`gl_rasterizer.cpp`의 `trace_file`, `OP:` 줄)을 켜는 조건을 찾아, 경고 화면 몇 프레임을 기록하고 분석하기. GLES 3.2에는 compute가 있으니 장기적으로는 범용 compute 백엔드도 후보.

### 5.4 그 외
- L/R 버튼 그림, 게임 문장 속 "○버튼" 같은 글자는 PS 표기 그대로임.
- 테스터 로그의 `Texture: 1920x1080 tile 14 ... 32 KiB past a 64 KiB boundary` 메시지 한 줄(영향 미확인).
- `show_fps`는 스위치에서 파일 저장이 안 됨(재시작하면 꺼짐). DCP 쪽 정책 때문.

---

## 6. 분석 자료 위치와 다시 얻는 법
- eboot: fSELF. ELF가 0x5d50부터 시작하고 텍스트 세그먼트 vaddr가 0이라 **이미지 오프셋 = 파일 오프셋 − 0x5d50**.
  - 사용자 폰에서 꺼내기: `./ps4nx_dump --extract "<PKG>" <폴더> eboot.bin`
- 한국어 묶음: `Odin2_OR_KO.CPK`(18MB), `Odin2_RE_KO.CPK`(34MB). 같은 방법으로 `--extract`.
  - 본 데이터는 `Odin2_{BT,OR,RE}_CN.CPK`(수백 MB~1GB)에 있음.
- 파일 목록: `ps4nx_dump`가 만드는 `game_files.txt`.
  - 큰 `.ftx` 예시: `ChrSelect.ftx` 25MB(BC3 4096²), `title.ftx`.
- 도구: `scripts/prompts/`의 `cpk.py`(extract), `ftex.py`(list/dump, BC3 디코드 가능), `patch_ftx.py`(BC3/BC7 재인코딩), `make_dcpx.py`, `patch_cpk.py`, `make_pxcpk.py`(아카이브 이름 대소문자 유지).

---

## 7. 사용자가 보낼 확인 방법
- 버전: L3+R3 → 시스템 → "업데이트 확인" 설명란 (`PS4NX Odin N`)
- 로그: 시스템 → 로그 보내기(폰 브라우저) → 맨 위 `odin_sphere_0NN.log` 또는 `odin_sphere_logs.zip`. 누적 기록은 `bringup.log`.
- 업데이트: 게임 안 "업데이트 확인"으로 받음. NRO로 실행하면 업데이트가 안 됨.
