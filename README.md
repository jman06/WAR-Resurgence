# WAR: Resurgence

*The Return of Arcade Warfare*

**An unofficial Windows x64 compatibility project for War: Final Assault.** Play the original arcade campaign with a mouse and keyboard using game files you supply. The launcher builds a game-specific runtime on your own PC.

[Setup](#get-started) · [How to Play](HOW-TO-PLAY.md) · [Development status](DEVELOPMENT-STATUS.md) · [Roadmap](#where-help-is-needed) · [Contributing](CONTRIBUTING.md)

## What works today

| Area | Status in contributor preview 821 |
| --- | --- |
| Game setup | Select a supported CHD and ROM ZIP on the main screen. The importer validates both files and creates a private installation. |
| Single player | A campaign playtest reached mid-level 3. A separate test started directly on level 8 and reached the final boss. **A full campaign playthrough is still unverified.** |
| Recent fixes | The local generator now includes a third missing entity routine used in the final boss fight. Mouse look switches on at world load, including the beginning of level 3. |
| Rendering and audio | DirectX 12 rendering and DCS audio work in the private test. Speed varies by hardware. Audio can break up when simulation falls behind. |
| Multiplayer | The offline lobby model is available for experiments. No live LAN matches have been verified. |
| Level design | The [layout editor](editor/index.html) can save and reopen grid sketches. Its maps cannot yet be loaded in the game. |

The contributor build and the private performance build have different compilation settings. See [what was tested](DEVELOPMENT-STATUS.md) before comparing results.

## Get started

Use Windows x64 and allow at least 6 GB free for game data, plus space for the extracted launcher and temporary compiler files.

Supply your own **March 23 WAR 1.5 CHD** (typically `warfa15.chd`) and matching **ROM ZIP** (typically `warfa.zip`). The archive must contain the supported `warboot.v19` and `warsnd.106` entries at its root. The verified `war42ce.bin` is also recognized. Only known revisions and encodings pass the checks. Renaming another version will not make it compatible.

### Portable Windows ZIP

1. From [Releases](https://github.com/jman06/WAR-Resurgence/releases), choose **WAR-Resurgence-821-Windows-x64.zip**. GitHub's automatic source archives omit the portable tools.
2. Extract the whole ZIP to a short local path such as `C:\Games`. Double-click **WAR-PC.exe** inside the extracted folder. The launcher uses the included Python, Tk, media libraries and compiler without changing your system settings.
3. Select **Import Game Files**, choose your CHD and ROM ZIP, then accept the new game folder or choose a new one outside the application folder. Select **Import and Build**. Setup can take several minutes.
4. Leave the CHD in place. On subsequent runs open **WAR-PC.exe** and select **Play Game**. Press **1** for a credit and **2** to start.

If the launcher asks for a compiler, check that you extracted the Windows ZIP and kept its `runtime` folder alongside the executable. See [portable components and source information](THIRD-PARTY-NOTICES.md).

### Developer setup from source

Install Python 3.13 with Tk and MinGW-w64 UCRT64 with GCC. Keep the project folder together.

1. Open PowerShell in the project folder. Set up the Python dependencies once. This example uses an environment outside the checkout.

   ```powershell
   py -3.13 -m venv "$env:LOCALAPPDATA\WAR-Resurgence-Python"
   $python = "$env:LOCALAPPDATA\WAR-Resurgence-Python\Scripts\python.exe"
   & $python -m pip install -r requirements-media.txt
   .\WAR-PC.exe --python $python
   ```

2. Choose **Import CHD + ZIP** on the Play screen or open the **Import Game Files** tab. Browse for the CHD, ROM ZIP and `gcc.exe` in the UCRT64 `bin` folder. Choose a **new** game folder outside the checkout. For example, use `C:\Games\WAR-Resurgence-data` if `C:\Games` exists.
3. Choose **Import and Build**. Setup checks the files, decodes the disk, generates local code, builds the runtime and verifies the result. Keep the CHD in place. The launcher never downloads game files or overwrites an existing installation.
4. Choose **Play → Play Game**. Press **1** to insert a credit and **2** to start. Choose a character with the arrows and left-click to confirm. Press **Esc → Options → How to Play** for the controls.

To reopen the launcher, use `.\WAR-PC.exe --python "$env:LOCALAPPDATA\WAR-Resurgence-Python\Scripts\python.exe"`. Double-clicking `WAR-PC.exe` uses an active virtual environment or a registered Python 3.13 installation, or asks for `python.exe`. Use the same Python environment in which you installed the dependencies.

**Already have a local installation?** Use **Play → Browse** and select its game folder. Choose **Check Installation** to validate it without starting a game. To pick up new translated routines or host changes from this release, build into a new folder. Keep your existing folder and saves intact.

## How this differs from MAME

[MAME](https://docs.mamedev.org/whatis.html) is a general-purpose emulation framework that models many machines and runs their software. This project targets one verified WAR program. It translates much of the original MIPS code ahead of time, then compiles it for Windows. You can run the resulting player without launching MAME.

1. The importer reads the original disk filesystem and locates the game executable. It verifies the supported revision before translation.
2. `tools/prepare_native.py` describes function boundaries, entry points and indirect calls. MidwayRecomp turns those regions into C on the player's PC. GCC builds the native executable.
3. The host still models guest memory, interrupts, timing, I/O, Voodoo graphics behavior and the DCS sound processor. Original game logic still depends on these devices. Some hardware code derives from MAME components. See the [third-party notices](THIRD-PARTY-NOTICES.md).
4. The setup process runs a short silent session to observe the local sound firmware. It uses those observations to specialize sound processing. The private build, generated source, saves and traces stay outside the repository.

An example of why contributors matter is the level-three stop. The original game asked for a function at an address inside a larger translated region. Naming the missing entry point lets the local translator generate a callable function. A recorded controller replay can then show whether it returns at the right point. [Technical notes and checks](DEVELOPMENT-STATUS.md) explain how to reproduce this work.

## Where help is needed

**Contributors and playtesters are welcome.** A short, repeatable bug report with the stage, weapon, hardware and steps to reproduce can be as useful as a patch.

| Priority | Work to take on |
| --- | --- |
| Campaign reliability | Finish level 3, test the remaining campaign in order, retry the laser against the final boss, try every weapon and check death, restart and level transitions. |
| CPU, GPU and sound | Measure emulated time against wall time. Profile CPU scheduling, DSP cost, GPU waits and framebuffer transfers. Compare integrated and discrete GPUs. Preserve correct speed on faster computers. |
| Original LAN | Start with two PCs, then four. Verify joining, respawning, scoring, level changes, disconnects and desynchronization. |
| Up to eight players | Explore a separate expanded LAN mode with additional spawn points, scoreboards and synchronized game state. Preserve the original four-player rules. |
| Level editor | Extend the offline prototype into a creator for original multiplayer arenas and new campaign levels. Add geometry, collision, spawns, pickups, objectives and AI navigation. |
| HD graphics | Explore optional higher-resolution rendering, improved texture filtering and widescreen UI. Keep an original presentation mode for visual comparisons. |
| Easier setup | Test fresh Windows installations, report unsupported media diagnostics and help simplify compiler and dependency setup. |

**Other arcade games?** *Gauntlet Legends* and *Gauntlet Dark Legacy* belong to the same [Vegas hardware family](https://github.com/mamedev/historic-mess/blob/master/src/mame/drivers/vegas.c). Some device models and the static recompilation approach might transfer. Each game would need its own loader, program map, timing checks and tests. Neither game has been attempted or is supported here.

Read the [extension plans](EXTENSIONS.md) and [contribution guide](CONTRIBUTING.md). Share sanitized summaries only. Keep ROMs, CHDs, generated code, firmware, game captures, full session logs and saves out of issues and pull requests.

## Credits and distribution

This project was **vibe-coded with Codex, Gemini and Claude**, with human direction and arcade playtesting. Gemini helped with static recompilation ideas. The project also benefited from the [CarnEvil: Retraumatised](https://github.com/Arawn-Davies/carnevil-retraumatised) project layout and setup approach. Original open-source contributors retain credit for their work.

This independent project has no affiliation with or endorsement from the original developers, publishers or rights holders. Game media is excluded. Supply only files you have the right to use. Local generation does not grant permission to redistribute game content or generated code.

**Contributor preview.** The project license and final third-party distribution review are pending. See the [media policy](INTELLECTUAL-PROPERTY.md), [notices](THIRD-PARTY-NOTICES.md) and [publication checklist](PUBLICATION-CHECKLIST.md).
