# Contributor preview 823

The contributor kit retains the 760 host baseline, 813 scheduling policy and 820 final boss cleanup routine. The Windows ZIP includes a local Python interpreter, Tk, the media libraries and a UCRT64 compiler. A source checkout still uses developer-installed tools. Both require the supported game revision.

## Evidence and limits

| Check | Result | Limit |
| --- | --- | --- |
| Human campaign session | Standard mode in private 816 reached the middle of level 3 and stopped at an unregistered indirect call. The earlier level-two routine ran twice. | A continuous run through level 3 and the later missions remains unverified. |
| Final boss | A separate level 8 playtest stopped during laser fire when the game requested an unregistered cleanup routine. | A repeat of the fight is needed to confirm the fix in live play. |
| Private 818 campaign replay | All 21,666 controller changes and six world and actor markers matched. The missing routine returned correctly. The test continued for ten simulated seconds, holding the final input. | A silent replay cannot evaluate live sound or the feel of a physical mouse. |
| Contributor generation | The local translator emitted three callable routines with the same operations as the private fixes after normalizing internal label names. | The contributor build does not inherit private profile-guided optimization. |
| Contributor mouse paths | Synthetic relative USB and remote fallback motion produced equal horizontal response before and after the delayed actor marker. | More hardware and human tests are welcome. |
| CHD import | The installer selected a nested CHD from a multi-disk ZIP, validated the disk and decoded it for local generation. | Only the known disk encoding passes validation. |
| LAN transport | Two native test processes on one Windows PC exchanged 130 frames in each direction without drops. Separate loopback checks covered late connection, reconnection and rejection of mismatched groups and codes. | No verified two-PC gameplay, mid-level entry or synchronized match. |
| Level authoring | JSON grid editor has offline tests. | No verified in-game custom map. |

On the test laptop, 892 active gameplay windows averaged about 57.5% of intended speed. The host received enough audio for roughly the same fraction of real time. The complete live run recorded 1,957 underruns. GPU synchronization reported no failures, while frame swaps caused 32,828 of 33,773 framebuffer readbacks. High GPU transfer volume and sound timing deserve separate measurements. These numbers describe a single private session.

## LAN diagnostics

The launcher starts a private TCP connection only for LAN Test. Two bounded shared-memory queues connect each Windows process to its own emulated Ethernet device. The translator includes the receive worker at 0x800C3F58. Preview 823 requires a fresh native build. The offline lobby model is independent of this transport.

After exit, inspect the LAN section of the latest local session result. Connections count authenticated links. Sent and received count transported frames, not synchronized game ticks. Dropped counts full inbound queues. Preserve the distinction between those counts, a successful cabinet Network Test and a playable match. Keep IP addresses, room codes, paths and session files private.

## Changes for implementers

- `tools/prepare_native.py` splits the verified March 23 executable at `0x80019E04`, `0x8001A0C4` and `0x80031FC4`. These are independent entry points called from `0x800491C0` and `0x80049160`. The local generator writes the translated bodies and dispatch table into the player's separate game folder. An unknown destination still stops execution.
- `source/inputs/include-000/native_diagnostic.c` clears previous motion and enables positional aim when a campaign world opens. The class-5 actor remains a separate diagnostic. On level three, original aim routines were already running more than 30 seconds before that marker. Entering a menu restores menu input.
- `source/inputs/include-010/war_live_view.c` adds the in-game **How to Play** option. It releases mouse capture while the guide is open and restores focus on return.
- `launcher_gui.py` offers Mission Select, Install Game, LAN Test and How to Play. Direct missions run from a temporary payload copy with separate saved progress. It keeps the previous game folder selected until the new installation passes its checks. Game files, generated source, profiles, saves and logs stay outside the checkout. The launcher remembers only the installation path.
- The local bootstrap observes 16 sound firmware sites during bounded execution with no visible gameplay or live audio. Specialization requires complete, consistent observations. A failed build leaves its diagnostics in the private data folder. Start a fresh import in a new folder or review the specific stage before retrying.

## Command line and tests

From the repository root, with the Python environment described in the [README](README.md#get-started) active, substitute your own paths.

```powershell
python -B war_pc.py gui
python -B tools/prepare_local.py all --chd C:/MyMedia/warfa15.chd --rom-zip C:/MyMedia/warfa.zip --data C:/Games/WAR-Resurgence-data --toolchain C:/MyTools/ucrt64/bin
python -B war_pc.py check --data C:/Games/WAR-Resurgence-data
python -B war_pc.py play --data C:/Games/WAR-Resurgence-data --schedule os
```

Run the `all` command only for a new installation. Individual stages are `prepare`, `generate`, `bootstrap`, `profile` and `specialized`. The optional developer flag `--raw-image` accepts a previously validated local disk image during preparation. The original CHD and matching ZIP are still required. If only the verified bootstrap is available, it can be selected by the launcher. It will have different performance.

Use `--schedule auto`, `os`, `four` or `performance` for controlled comparisons. Auto falls back to Windows scheduling without a compatible local profile. The native player uses its own DCS implementation for audio. The Python audio packages are used during disk preparation.

```powershell
python -B -m unittest discover -s tests
python -B tools/check_host_input.py --toolchain C:/MyTools/ucrt64/bin --output C:/Games/WAR-input-checks
node tests/layout.cjs
node tests/editor.cjs
```

The native input checks need a new output folder outside the project. For launcher source changes, run `python -B build_launcher.py --toolchain C:/MyTools/ucrt64/bin` in a clean build copy without an existing `WAR-PC.exe`. The manifest covers the exact source and binary files. Review changed entries and refresh hashes before validating a modified kit.

For performance changes, bracket each trial with two reference runs from identical initial state and inputs. Compare images, PCM, save state and instruction checkpoints. Repeat independently before promoting a setting. Share aggregate measurements and sanitized hardware descriptions only. See [the test checklist](TEST-CHECKLIST.md) and [extension plans](EXTENSIONS.md).
