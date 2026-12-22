# План порту MarathonRecomp на Nintendo Switch 1 (homebrew, `.nro`)

**Виконано: версія 1.0.0 (2026-12-22).** Нижче — початковий план по фазах. Позначки «зібрано, без запуску» застарілі: фази 0-4 працюють на консолі. Що вийшло — [SWITCH_OPTIMIZATION.md](SWITCH_OPTIMIZATION.md).

Ціль: збірка `.nro`, що запускається в title override (тримати R при запуску гри), з нінтендівськими іконками кнопок.

Що вже є: проєкт збирається під ARM64 (Windows ARM64, macOS), тому згенерований PPC→C++ код і SIMD під AArch64 мають працювати. Аудіо, ввід і ОС винесені за драйвери (`apu/driver`, `hid/driver/sdl`, `os/{win32,linux,macos}`) — для Switch додається ще одна реалізація.

Оцінка: ~6–10 місяців для однієї людини. Найдовше — фаза 4, найризикованіше — фаза 5.

## Фаза 0. Тулчейн (1–2 тижні)
- [x] devkitPro: devkitA64, libnx, `deko3d`, `uam`, `switch-ffmpeg`, `switch-freetype`, `switch-curl`, `switch-zlib` (dkp-pacman). `switch-mesa` — лише якщо знадобиться запасний OpenGL.
- [x] devkitA64 GCC 16.1: clang-вбудовані функції згенерованого коду закриває `toolchains/switch_gcc_compat.h` (перевірено компіляцією `ppc_context.h` + simde; `[[clang::musttail]]` GCC ігнорує — shortcut).
- [x] devkitPro встановлено (`C:\devkitPro`), libnx-виклики `os/switch` і `memory.cpp` проходять компілятор.
- [x] **`.nro` збирається** (`out/build/switch-Release/MarathonRecomp/MarathonRecomp.nro`, 67 МБ; ELF 356 МБ):
  - `cmake --preset switch-Release` && `cmake --build --preset switch-Release` (нативні CMake + Ninja; хостові інструменти з `out/host-tools-bin`).
  - `toolchains/switch.cmake` — `Switch.cmake` devkitPro без вимоги msys2: з msys2-CMake шляхи `/d/...` потрапляють у PCH і depfile, які нативний gcc не читає. `DEVKITPRO=C:/devkitPro` задає пресет (його читає `switch.specs`).
  - Бібліотеки, що на ПК приходять з інструментами (fmt, toml++, xxHash, zstd, XenonUtils), збираються крос-компілятором у гілці `NINTENDO_SWITCH`. ffmpeg — з portlibs, freetype — з виправленими шляхами залежностей.
  - GCC-сумісність: `-Wno-changes-meaning`; `be()` value-init (enum); `Sonicteam::SoX::Audio::Sound` — struct з `ID()` замість union з анонімною структурою; `toolchains/switch_include` (шими `sys/mman.h` для XenonUtils, `timegm` для implot); libnx-заголовки в `extern "C"` (`os/switch/libnx.h`).
  - Сайд-ефекти на Switch: ShiftJIS → лише ASCII (нема iconv), «відкрити сайт» — no-op, ImGui без shell-функцій, LTO поки вимкнено для швидкості ітерацій (`-DCMAKE_INTERPROCEDURAL_OPTIMIZATION=OFF`).
- [x] Файли гри з дампу: `tools/extract_xiso_files.ps1 <iso>` кладе `default.xex`, `shader.arc`, `shader_lt.arc` у `MarathonRecompLib/private` (перевірено на ISO Xbox 360, XEX2).
- [x] Хостові інструменти: `toolchains/host_tools` (окремий нативний configure). На MinGW GCC: `-DMARATHON_RECOMP_OPTIMIZE_TOOLS=OFF -DCMAKE_EXE_LINKER_FLAGS=-static`; зібрані `XenonRecomp`, `file_to_c`, `xexshaderextract`. Для GCC переписано 2 union у `XenonUtils/xbox.h`, `xdbf.h` (сабмодуль XenonRecomp — віддати upstream).
- [x] XenonRecomp на нашому `default.xex` → 150 файлів (`ppc_recomp.0..145`), як і чекає CMake. Усі 147 `.cpp` компілюються devkitA64 `-O2 -mcpu=cortex-a57` без помилок і попереджень (~56 МБ `.o`, ~2,5 хв у 12 потоків).
- [x] `XenosRecomp` (шейдери): на GCC/MinGW не збирається (clang-розширення, DXC через `__uuidof`); зібрано clang-cl (LLVM 23.1.7 з winget) у середовищі VS BuildTools → `out/build/host-tools-clang`. Хостові інструменти на статичному CRT, як основна збірка.
- [x] `u8extract`: zlib з vcpkg (`thirdparty/vcpkg`, `vcpkg install zlib:x64-windows-static --classic`, поза теками з `vcpkg.json`). Для самої гри на Switch ще знадобиться `switch-zlib` з devkitPro.
- [x] Шейдери з дампу: `shader.arc` + `shader_lt.arc` + `xexshaderextract` → 2251 файл; XenosRecomp (з `MARATHON_RECOMP`, задається в `toolchains/host_tools`) → `shader_cache.cpp`, 917 шейдерів, SPIR-V 4,2 МБ — вхід для фази 4 (SPIR-V → GLSL → `.dksh`).
- [x] `MarathonRecompLib`: для GCC `-ffp-contract=off -frounding-math` замість clang-only `-ffp-model=strict`.
- [~] Ціль: бінарник стартує на залізі — **у процесі** (див. «Запуск на консолі» нижче). Дійшли до конструктора `Memory`; падіння були в налаштуванні купи й мапінгу пам'яті гостя, обидва виправлені, останній варіант ще не перевірено.

## Фаза 1. Пам'ять (2–3 тижні) — критично
- [x] (перевірено на залізі) Купа: `__libnx_initheap` у `kernel/memory.cpp`. hbloader передає купу як heap override, а на початку купи лежить сам `.nro` (змаплений як код) — купу можна змінювати лише зверху і брати від `envGetHeapOverrideAddr()`, не від бази купи (інакше перший `malloc` пише в код → «Програма закрита»). Купа ділиться: newlib до 2 ГБ + пул гостя 1,125 ГБ.
- [x] (перевірено на залізі) `svcMapPhysicalMemory` недоступний: `0xFA01` (InvalidState) — потрібен system resource size у NPDM, а в title override NPDM хост-гри.
- [x] (перевірено на залізі) `svcMapMemory` не годиться: у 39-бітному просторі мапить лише в stack-область (2 ГБ). Розмір простору залежить від хост-гри (бачили 36-біт: alias 6 ГБ і 39-біт: alias 64 ГБ).
- [x] (перевірено на залізі) Пам'ять гостя: 4 ГБ у ASLR-області (`virtmemFindCodeMemory` + `virtmemAddReservation`), сторінки по 64 КБ з пулу мапляться `svcMapProcessCodeMemory` + `svcSetProcessMemoryPermission(Perm_Rw)` (як hbloader мапить `.nro`), обнуляються; `UpdateHostPages`. Фізичний діапазон гостя забезпечено на 512 МБ.
- [ ] (зібрано, не перевірено) Решта 4 ГБ гостя мапиться при першому зверненні (обробник винятків libnx), бо гра читає невиділені адреси й чекає нулів.
- [x] Лише title override (тримати R на грі): з альбому — текстовий екран з поясненням (`SwitchFatal`).

## Фаза 2. Платформний шар (1–2 тижні)
- [x] (зібрано, без запуску) `os/switch/*` за зразком `os/linux`: шляхи `sdmc:/switch/MarathonRecomp/`, лог у файл, мова через `setGetSystemLanguage`, «реєстр» у файлі.
- [ ] Гостьові потоки: розмір стека, прив'язка до ядер 0–2.
- [x] (зібрано, без запуску) Без інсталятора і `nativefiledialog`: гру встановлюють на ПК і копіюють на SD.

## Фаза 3. Вікно, ввід, аудіо (2–3 тижні)
- [x] SDL3 без офіційного порту: `thirdparty/sdl_switch` збирає портабельне ядро SDL 3.4 з власним `SDL_build_config.h` (pthread і час з newlib/libnx, решта драйверів dummy; сабмодуль SDL без змін). 
- [x] (зібрано, без запуску) Вікно: SDL-вікно лише логічне, картинка йде у swapchain deko3d на `nwindowGetDefault()`.
- [x] (зібрано, без запуску) Відеодрайвер SDL для Switch: `thirdparty/sdl_switch/SDL_switchvideo.c` (через `SDL_VIDEO_DRIVER_PRIVATE`, як dummy без поверхні): `PumpEvents` викликає `appletMainLoop()` (false → `SDL_EVENT_QUIT`), `appletHook` дає фокус (`SDL_SetKeyboardFocus` → FOCUS_GAINED/LOST + DID_ENTER_BACKGROUND/FOREGROUND) і зміну док/handheld (`WINDOW_RESIZED` 1920×1080 / 1280×720).
- [x] (зібрано, без запуску) `apu/driver/audren_driver` на libnx `audout` (48 кГц, стерео s16, кільце з 12 буферів по 256 семплів); вибір у `apu/audio.cpp` через `__SWITCH__`, у CMake — замість `sdl3_driver.cpp`.
- [x] (без запуску) Джойстик SDL3 для Switch: `thirdparty/sdl_switch/SDL_sysjoystick_switch.c` (libnx pad, P1+handheld, 16 кнопок + 4 осі, позиційна розкладка Nintendo), підключений через `SDL_JOYSTICK_PRIVATE`; гра читає його через gamepad API без змін.
- [x] (зібрано, без запуску) ffmpeg для Switch: `toolchains/build_switch_ffmpeg.sh` — ffmpeg 7.1 + патч xmaframes з `ffmpeg-core` (у `switch-ffmpeg` devkitPro його нема; хунк `codec_id.h` дописується вручну), набір декодерів як у ПК-збірки (XMA, WMV3/WMA, H.264…) → `out/ffmpeg-switch`, лінкується повними шляхами. Відео (WMV) і XMA-аудіо декодуються ним.

## Фаза 4. Графіка (2–4 місяці)
- [~] (зібрано, без запуску) Бекенд `plume` під deko3d: `gpu/plume_deko3d.cpp` (+ `plume_deko3d_convert.cpp` — формати й стани). Підміняє Vulkan (`CreateVulkanInterface` на Switch → `CreateDeko3DInterface`), тож гра лишається на шляху SPIR-V. Готово: пристрій, черги, паркани/семафори (DkFence), буфери й текстури (окремий memblock на ресурс — shortcut), view, семплери, framebuffer, clear, viewport/scissor, копіювання й resolve, стани пайплайна (растеризація, блендинг, глибина/трафарет, вершинний формат), swapchain 1280×720 через `nwindow`. Бар'єри — повні.
  - [x] (зібрано, без запуску) Прив'язка ресурсів за контрактом `gpu/plume_deko3d_shader.h`: набір текстур → image descriptor set deko3d, набір семплерів → sampler descriptor set (індекс дескриптора = id, шейдери беруть bindless-хендл `image | sampler << 20`), буферний набір → SSBO 0; константи гри — UBO 0/1/2 за адресою (`SetRootDescriptor` на Switch іде гілкою D3D12), спец-константа — UBO 3, push-константи — UBO 4 (обидва оновлюються в потоці команд `dkCmdBufPushConstants`); перепризначення вершинних входів із заголовка `MRDK` перед DKSH.
  - [x] Дослідження шейдерів: усі 917 шейдерів гри конвертуються в DKSH (cbuffer-варіант XenosRecomp з `toolchains/shader_common_deko.h` → DXC → spirv-cross → пост-обробка `toolchains/spirv_to_dksh.ps1` → uam). uam: працює `GL_ARB_bindless_texture`, не працюють окремі texture+sampler, `constant_id`, push_constant, локації входів > 15.
  - [ ] Перевірити на залізі канали `B5G6R5` → `RGB565` (і що `B5G5R5A1` не підтримано).
  - [x] (зібрано, без запуску) Власні шейдери рушія (imgui, copy/resolve, gamma, movie, burnout blur, conditional survey — 17 шт.): CMake на Switch робить dxc → SPIR-V → `toolchains/engine_shader_to_dksh.ps1` (spirv-cross + пост-обробка + uam) → `MRDK`+DKSH → `g_<name>_dksh`; `CREATE_SHADER` бере їх. Вказівникові читання `g_PushConstants.*Constants` переписані на UBO 0/1/2, прості push-структури — UBO 4.
- [x] (зібрано, без запуску) Шейдери гри запікаються в кеш при збірці (`MarathonRecompLib/CMakeLists.txt`, лише Switch): XenosRecomp з `shader_common_deko.h` → `dksh_pack extract` → `spirv_to_dksh.ps1 -InDir` (паралельно, ~10 с на 917) → `dksh_pack pack` → `dksh_cache.cpp` (zstd, таблиця за хешем, обгортка `MRDK`); `guest_shader.cpp` бере DKSH за хешем запису кешу.
- [ ] Перевірити `gpu/` на resolve глибини, MSAA, формати, обхід triangle strip.
- [ ] Запасний варіант: бекенд OpenGL на `switch-mesa` (простіше, але фризи і повільніше).
- [ ] 720p у доці, 540–600p у портативі.

## Фаза 5. Продуктивність (1–2 місяці, без гарантій)
- [x] Профайлинг, рідні версії гарячих функцій, PGO, GPU: 60 FPS на CPU 1326 / GPU 614 МГц майже всюди (run65). Підсумок — [SWITCH_OPTIMIZATION.md](SWITCH_OPTIMIZATION.md). LTO й `-O3` не вмикали.
- Ризик: 3×A57 @1,02 ГГц проти 3×3,2 ГГц Xenon плюс byteswap — може бути нижче 30 FPS.

## Фаза 6. Нінтендівські іконки (1–2 тижні, паралельно на ПК)
- [x] `EControllerIcons::Nintendo`, `PeripheralVendor::Nintendo`, автовизначення Pro Controller / Joy-Con.
- [x] Іконки Nintendo в меню порту й у підказках гри (perf39, perf41): у грі кнопки за розташуванням, як на Xbox, у меню — за написами.
- [x] Внутрішньоігрові текстури: `button_bc_diff_switch*.bin`, генератор `switch/scripts/make_switch_button_diff.js`.
- [ ] Тексти підказок `msg_hint_*.mst`.

## Фаза 7. Стабілізація й реліз (1+ місяць)
- [ ] Усі рівні, збереження, кат-сцени, сон/пробудження, док↔портатив, HOME.
