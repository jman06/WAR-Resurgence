# WAR: Resurgence

*The Return of Arcade Warfare*

**An unofficial Windows x64 compatibility project for War: Final Assault.** Play the original arcade campaign with a mouse and keyboard using game files you supply. The launcher builds a game-specific runtime on your own PC.

[Install](#get-started) | [ZIP contents](#whats-inside-each-zip) | [Controls](HOW-TO-PLAY.md) | [LAN test](#two-pc-lan-test) | [Test results](DEVELOPMENT-STATUS.md) | [Roadmap](#where-help-is-needed) | [Contribute](CONTRIBUTING.md)

## What's inside each ZIP?

**Extract the [Windows launcher ZIP](https://github.com/jman06/WAR-Resurgence/releases/latest). Keep your two game ZIPs compressed.** Open **WAR-PC.exe**, select **Install Game** and choose your own game files as shown below.

| Launcher field | Choose this ZIP | Required contents |
| --- | --- | --- |
| **CHD** | `warfa-chd.zip` | `warfa15.chd` |
| **ROM ZIP** | `warfa.zip` | `warboot.v19` and `warsnd.106` |

### `warfa.zip` goes in **ROM ZIP**

Both files must be at the top level of the ZIP, outside any subfolder.

| File | Size in Windows | Needed for setup |
| --- | ---: | --- |
| `warboot.v19` | 512 KB | Required for startup |
| `warsnd.106` | 32 KB | Required for sound |

Setup also accepts the verified `war42ce.bin` if your archive includes it.

### `warfa-chd.zip` goes in **CHD**

You may see three disks in this ZIP. Setup finds the supported WAR 1.5 disk automatically, even inside a subfolder. **Only `warfa15.chd` is required.** You can leave the other two disks in the ZIP.

| File | Size in Windows | Needed for setup |
| --- | ---: | --- |
| `warfa.chd` | 809,910 KB | Optional, ignored |
| `warfa15.chd` | 233,719 KB | **Required** |
| `warfaa.chd` | 235,155 KB | Optional, ignored |

The sizes above are the uncompressed sizes shown in Windows Explorer. Setup verifies the file contents, so renaming a different disk won’t make it compatible. If you already extracted `warfa15.chd`, choose **Loose CHD** in the file picker.

**If import fails**, check that the two ZIPs are in the correct fields. A nested ROM folder or another ZIP inside the ROM ZIP will fail validation. A disk archive containing only `warfa.chd` or `warfaa.chd` is missing the supported disk. [See installation steps](#portable-windows-zip).

## Windows preview 824

Download the Windows ZIP under **Releases** for the tabbed game settings and the latest mission fixes. The source checkout here is still at 823. The latest crash fixes need more gameplay testing.

### Performance and game speed

Depending on your CPU, GPU and the scene, you may see **roughly 30–60 FPS**. This is an estimate. Frame rates can fall outside that range.

The window title shows two numbers. **FPS** counts frames displayed per second. **Guest** estimates how fast the arcade game is running relative to its intended speed. The target is **100% Guest**. For example, at 60 FPS and 60% Guest, the picture can look smooth while movement feels slow and audio cuts out.

**Improving game speed across different PCs is a top priority.** If you see a slowdown, please include your CPU, GPU, mission, what was happening on screen, and both readings from the window title in your [issue report](https://github.com/jman06/WAR-Resurgence/issues).

[Windows x64 downloads](https://github.com/jman06/WAR-Resurgence/releases) include the compiler and Python. Bring your own **CHD ZIP** and **ROM ZIP**. Setup builds the game locally and can create a desktop shortcut.

### What works and what needs testing

| Area | Available today | Still needs testing |
| --- | --- | --- |
| Campaign | Full campaign and direct starts for all eight stages, including the bonus stage | A continuous playthrough past the middle of level 3. Direct starts do not verify progression. |
| Stability | Added routines for crashes in level 3 and during the final fight | Replay the final boss with the laser and test rocket impacts, deaths and restarts. |
| Mouse and keyboard | WASD, mouse aim, firing and updated aim handling at level transitions | Check the start of level 3 with USB mice and Remote Desktop. |
| Graphics and audio | DirectX rendering, software fallback and DCS sound | Compare simulation speed and audio dropouts on different hardware. |
| LAN | Optional two-PC host and join test. Local frame transfer and reconnect tested. | Cabinet discovery, synchronized gameplay, joining mid-level and finishing a match on two PCs. |
| Level editor | [Save and reopen layout sketches](editor/index.html) | Loading custom maps in the game is still planned. |

See [test results and limitations](DEVELOPMENT-STATUS.md) for the measurements from the private test build. The contributor build uses different compiler settings.

## Get started

Use Windows x64 and allow at least 7 GB free for game data, plus space for the extracted launcher and temporary compiler files.

### Portable Windows ZIP

1. From [Releases](https://github.com/jman06/WAR-Resurgence/releases), choose **WAR-Resurgence-824-Windows-x64.zip**. GitHub's automatic source archives omit the portable tools.
2. Extract the whole ZIP to a short local path such as `C:\Games`. Double-click **WAR-PC.exe** inside the extracted folder. The launcher uses the included Python, Tk, media libraries and compiler without changing your system settings.
3. On **Install Game**, select both ZIPs and a new or empty install folder. The desktop shortcut is enabled by default. Choose **Install Game** to copy the inputs, prepare the local runtime and verify the installation.
4. Open **WAR Resurgence** from your desktop or run `Launcher/WAR-PC.exe` inside the installation. Keep its **Launcher**, **Game** and **Media** folders together. The installer and original downloads can be stored separately.
5. Press **N** for the campaign or use a mission key below. Press **1** to add a credit, then **2** to start.

| Key | Destination |
| --- | --- |
| N | Full campaign with your normal save |
| D, O, A | 1 Drop Zone, 2 Outer Bunkers, 3 The Arena |
| G, F, M | 4 The Barracks, 5 Factory Gates, 6 Munitions Line |
| H | 7 Hive Ship, the boss stage |
| B | 8 Final Assault, the bonus stage |

The first six missions have the six hidden Pentabolt pieces. In campaign play, all six unlock the secret eighth stage after Hive Ship. Direct starts use separate mission saves and never award pieces to your campaign. Press **Esc** in the game to access **Options**. Change the renderer under **Video** or select **CPU scheduling** for the next launch.

If you see a compiler picker, check that you extracted the entire Windows ZIP with its `runtime` folder. See [component and source information](THIRD-PARTY-NOTICES.md).

### Developer setup from source

Install Python 3.13 with Tk and MinGW-w64 UCRT64 with GCC. Keep the project folder together.

1. Open PowerShell in the project folder. Set up the Python dependencies once. This example uses an environment outside the checkout.

   ```powershell
   py -3.13 -m venv "$env:LOCALAPPDATA\WAR-Resurgence-Python"
   $python = "$env:LOCALAPPDATA\WAR-Resurgence-Python\Scripts\python.exe"
   & $python -m pip install -r requirements-media.txt
   .\WAR-PC.exe --python $python
   ```

2. Choose **Install Game**. Select the disk, ROM ZIP, UCRT64 compiler and a new or empty install folder. A source checkout still uses that Python environment.
3. Choose **Install Game** and allow the local build to finish. With the portable download the tools are included and setup asks only for game files and a destination.

**Already have an installation?** Select **Install Game** and **Open existing installation**. Choose the installation root or its game data folder. Older installations keep their original native features. Rebuild in a new folder to pick up changes to the in-game menu.

## Two-PC LAN test

Use the **same Windows build on both PCs**. Opening a previous installation keeps its older network device. Mission Select stays offline. LAN uses separate host and join saves.

1. On the first PC, open **LAN Test** and select **Host a game**. Choose the private IPv4 address of the network shared by both PCs and a group from A to D. Share the IP, group and generated room code privately with the other player.
2. Choose **Play solo and host**. Start immediately or wait at the title screen. The host keeps listening while the game runs. A second PC can connect later. The arcade game decides when it can enter play.
3. On the other PC, open **LAN Test**, select **Join a host**, enter the same address, group and code, then choose **Join game**.
4. On each cabinet press **F2**. In **Game Adjustments**, use the same **Color** on both and set **Server** to **Yes** only on the host. Run **Network Test** on both. Return to the title screen and try starting together. The launcher group pairs the two PCs. Cabinet settings are separate.
5. Close the game to stop hosting. If you report a problem, include whether the launcher connected, whether the cabinet saw its peer and the first point where play diverged.

Use a trusted private network. The host listens on TCP port 32823 on the selected address. The room code authenticates the connection. Traffic is unencrypted. Avoid public networks and port forwarding. Windows may ask for private network access. This preview leaves firewall rules unchanged. The address 127.0.0.1 is for local testing only.

## How this differs from MAME

[MAME](https://docs.mamedev.org/whatis.html) is a general-purpose emulation framework that models many machines and runs their software. This project targets one verified WAR program. It translates much of the original MIPS code ahead of time, then compiles it for Windows. You can run the resulting player without launching MAME.

1. The importer reads the original disk filesystem and locates the game executable. It verifies the supported revision before translation.
2. `tools/prepare_native.py` describes function boundaries, entry points and indirect calls. MidwayRecomp turns those regions into C on the player's PC. GCC builds the native executable.
3. The host still models guest memory, interrupts, timing, I/O, Voodoo graphics behavior and the DCS sound processor. Original game logic still depends on these devices. Some hardware code derives from MAME components. See the [third-party notices](THIRD-PARTY-NOTICES.md).
4. The setup process runs a short silent session to observe the local sound firmware. It uses those observations to specialize sound processing. The private build, generated source, saves and traces stay outside the repository.

An example of why contributors matter is the level-three stop. The original game asked for a function at an address inside a larger translated region. Naming the missing entry point lets the local translator generate a callable function. A recorded controller replay can then show whether it returns at the right point. [Technical notes and checks](DEVELOPMENT-STATUS.md) explain how to reproduce this work.

### What we plan to optimize

When you fire a weapon, the game updates the shot, sends a sound command and queues graphics work. Those tasks share the arcade machine's timing. The sound processor and graphics hardware handle separate parts of the action.

- **MIPS game code.** Setup uses static recompilation to translate much of the arcade CPU code into C and compile it for Windows ahead of time. We want to measure how much time the PC still spends looking up indirect calls and checking device timing.
- **DCS audio.** The digital signal processor (DSP) runs sound firmware. Setup already specializes selected DSP instructions using a short local run. We want to speed up the most frequently executed audio code while keeping the audio buffer supplied.
- **Voodoo graphics.** The renderer processes the arcade game's drawing commands. We want to reduce waits between the CPU and GPU and avoid copying frame data back to the CPU when the game doesn't need it.

We will compare the same gameplay on different PCs, tracking Guest speed, frame times and audio dropouts. The goal is to keep the game running at its intended speed on slower and faster hardware alike. [See the performance measurements and their limits](DEVELOPMENT-STATUS.md#evidence-and-limits).

## Where help is needed

**Contributors and playtesters are welcome.** A short, repeatable bug report with the stage, weapon, hardware and steps to reproduce can be as useful as a patch.

| Priority | Work to take on |
| --- | --- |
| CPU, GPU and sound | Measure emulated time against wall time. Profile CPU scheduling, DSP cost, GPU waits and framebuffer transfers. Compare integrated and discrete GPUs. Preserve correct speed on faster computers. |
| Campaign reliability | Finish level 3, test the remaining campaign in order, retry the laser against the final boss, try every weapon and check death, restart and level transitions. |
| Original LAN | Verify two PCs before extending the transport to four. Verify joining, respawning, scoring, level changes, disconnects and desynchronization. |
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
