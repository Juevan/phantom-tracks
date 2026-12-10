# Phantom Tracks NX

Ports nativos de **The Legend of Zelda: Phantom Hourglass** e **The Legend of Zelda: Spirit Tracks** para **Nintendo Switch** (`.nro`), baseados no projeto upstream [Phantom Tracks](https://github.com/dguillot-gh/phantom-tracks). O código ARM9 de cada jogo é recompilado estaticamente para C e compilado antecipadamente para AArch64 (`devkitA64`), enquanto o restante do hardware DS é emulado com [melonDS](https://github.com/melonDS-emu/melonDS) sobre Mesa `drm_nouveau` / OpenGL 4.3 e SDL3 shim nativo via `libnx`.

> **Nenhum dado de jogo está incluído.** Cada `.nro` precisa ser compilado a partir do seu próprio dump `.nds` listado em `games/<jogo>/scripts/game.json` e executado no console junto da ROM em `sdmc:/switch/<Jogo>/rom/`.

## Estrutura do repositório

- `docker/` — `Dockerfile.switch` com ambiente devkitA64 / portlibs Switch
- `engine/` — runtime compartilhado, recompilador (`recompiler/`), `third_party/melonDS`, shim SDL3/EGL Switch (`frontend/switch/`), testes e helpers CMake (`SwitchGame.cmake`)
- `games/ph/` — **Phantom Hourglass** (`frontend/`, `config/`, `scripts/game.json`, `tests/`)
- `games/st/` — **Spirit Tracks** (`frontend/`, `config/`, `scripts/game.json`, `tests/`)
- `scripts/BUILD-SWITCH.ps1` — script único de build no Windows + Docker para gerar os `.nro`

## Compilando para Nintendo Switch

Pré-requisitos no Windows: Visual Studio Build Tools (`clang-cl`, `lld-link`, Ninja, CMake) e Docker Desktop.

```powershell
# Ambos os jogos (usa as ROMs detectadas em D:\Roms\Nintendo DS, priorizando PT-BR)
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\BUILD-SWITCH.ps1

# Ou especificando jogo / ROM explicitamente com rebuild limpo:
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\BUILD-SWITCH.ps1 -Game ph -PhRom "D:\Roms\Nintendo DS\Zelda-Phantom-BR.nds" -Clean
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\BUILD-SWITCH.ps1 -Game st -StRom "D:\Roms\Nintendo DS\Zelda-Spirit-BR.nds" -Clean
```

Os arquivos compilados são gerados em `E:\Repositorios\games\Switch\{PhantomHourglass,SpiritTracks}\`.

## Testes unitários no host

```powershell
cmake -B games/ph/build/release -S games/ph -DFFCC_BUILD_TESTS=ON
cmake --build games/ph/build/release --parallel
ctest --test-dir games/ph/build/release --output-on-failure
```

## Trazendo melhorias do upstream

```powershell
git fetch upstream
git log main..upstream/main --oneline
git cherry-pick <hash>   # ou: git cherry-pick -m 1 <merge-commit>
```

## Licença

GPL-3.0 ([LICENSE](LICENSE)). Veja `games/ph/NOTICE.md` e `games/st/NOTICE.md` para créditos e licenças de terceiros.
