# Contributing to WAR: Resurgence

Start with a reproducible issue. Include the preview number, Windows version,
CPU, GPU, renderer, power source and the smallest sequence of steps that shows
the problem. For crashes, include the level, weapon, action and a sanitized
stop reason. For controller problems, note whether you used a local mouse or
Remote Desktop. See [the roadmap](README.md#where-help-is-needed) for projects.

Keep changes small and reviewable. Preserve original guest instructions, clocks,
interrupts, filesystem behavior and hardware evidence. Never force initialization
or completion flags, and keep original media and game-derived code private.

Do not submit ROM/CHD files, extracted media, translated game functions, firmware
opcode specializations, game captures, NVRAM, personal profiles or unsanitized
logs. Use synthetic boundary fixtures and sanitized summaries in pull requests.
Do not add credentials, private contact information or machine-specific paths.

Validate untrusted files, lengths, ranges, archive members and compiler arguments.
Use managed memory and bounded buffers; avoid shell command composition and
unsafe deserialization. Dependency changes must explain their purpose, provenance,
version pin and license. Retain all required third-party notices.

Measure changes in the actual affected scenario. Keep correctness evidence distinct
from timing and human verification. Run focused checks for a change and the stable
suite at milestones. Use python-B for developer tests so local bytecode paths do
not enter the source tree. Live LAN tests need a permitted machine and are deferred.

The project contribution license is pending; resolve licensing before accepting
outside contributions or publishing the repository.
