# Hands-on test checklist

Build with your own supported CHD/ROM ZIP on a permitted Windows x64 PC. Keep
the private data/build directory outside the source repository. Run `check`
first. No administrator installation or networking is required.

- Open **Import Game Files** from the main menu. Cancel each picker once,
  reject an unsupported ZIP and confirm existing folders are preserved.
  On a fresh install, verify that the game folder stays outside the checkout.
- Compare **How to Play** in the launcher and under **Esc → Options**.
  Verify focus, pointer release and mouse capture when returning to play.
- Start level 3 with small mouse movements. Compare turns before and after
  the first minute, then continue past the previous mid-level stop if possible.

- Startup: Midway logo, title, repeating attract scenes; compare original aspect
  and frame pacing. Confirm startup/calibration audio.
- Controls: 1 coin press/release, 2 Start; choose every character without runaway
  menu motion. Confirm left click selection and separate gameplay look behavior.
- Mouse: turn both directions, test up/down and Invert Y, adjust horizontal
  sensitivity then resume. Confirm clicks stay inside fullscreen, and focus
  loss/menu opening releases capture safely. RDP can limit input at client edges;
  also test directly at the home PC. Arrows are optional diagnostic inputs.
- Gameplay: movement, jump, View, fire/discard; first mission, death/restart and
  completion; mission-two underground and rocket impact. Record exact actions
  and private stop logs if a crash returns.
- Audio/speed: first intro (“Welcome comrades”), second intro, heavy enemy fire
  and explosions. Record brief cutouts/ducking and guest-real-time percentage,
  rather than relying on presentation FPS alone.
- Persistence: change host sensitivity/Invert Y and original Blood setting;
  close/reopen and verify each survives in your own private state.
- Compare software and D3D12/D3D11 (`gpu`) with identical scenes. This source
  build has no distributed developer PGO data or performance guarantee.

Do not upload private media, generated code, runtime binaries, NVRAM, settings,
profiles or captures. Networking tests require a separate permitted machine and
are deferred. This checklist is pending human verification, not a pass report.
