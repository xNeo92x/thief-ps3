# Thief Gold for PlayStation 3: notes for Claude

A PS3 port of the Dark Engine for Thief Gold, based on dima424658/darkengine
(commit 2d6c131, branch ai-rework). Design, measurements and the state of the
work are in `docs/ps3-port.md`; read it first.

## Goal

- Thief Gold on a real PS3 (custom firmware, webMAN), fixed 1920x1080 in 16:9,
  at least 60 fps. Use the RSX, the SPUs and both PPE threads efficiently.
- A project of its own. Only the controls come from the PS2 port
  (`thief-ps2`): pad bindings, bow handling, aim assist, menu navigation.
- The Dark Engine is a rough template. Replace what does not suit the PS3 with
  an own design; only the behaviour in the game has to match the original.

## Rules

- Never commit, copy or distribute game assets. The user supplies their own.
- This repository is public. No console identifiers (IDPS, PSID, MAC), no
  addresses of the user's network, no personal data. The console's address
  comes from the environment (`PS3_HOST`).
- Ask before downloads, and name the file, the source and the size.
- On the console write only below the port's own title folder. Never touch
  other games or system settings.
- Start a build on the console only when it shows the XMB. Never restart the
  game while the user is playing; ask first. Watch the temperatures.
- Test on the real console only, not in an emulator and not with a build for the
  PC: both differ too often. Keep the output short, and keep the game silent
  (`ps3.py run` mutes it unless told otherwise).
- In tests, do what a player would do: look along the way or at the opponent.
  Strike where somebody can be hit.
- Answer the user in German; code, documents and commit messages in English.
