# Installing a GitHub release on macOS

Syllabender's zero-cost releases are not signed with an Apple-issued Developer ID and are not notarized. macOS therefore cannot verify the publisher through Gatekeeper. The source, CI recipe, checksums, and installer are public so users can inspect exactly what is built and changed.

## Installer

After extracting the release archive, inspect `install-macos.sh` and run it from Terminal:

```bash
./install-macos.sh
```

It asks before changing anything, requires no administrator access, backs up an existing Syllabender bundle, removes quarantine only from the newly copied Syllabender artifacts, and applies/verifies local ad-hoc signatures.

## Equivalent manual steps

```bash
mkdir -p "$HOME/Applications"
mkdir -p "$HOME/Library/Audio/Plug-Ins/Components"
mkdir -p "$HOME/Library/Audio/Plug-Ins/VST3"

ditto artifacts/Syllabender.app "$HOME/Applications/Syllabender.app"
ditto artifacts/Syllabender.component "$HOME/Library/Audio/Plug-Ins/Components/Syllabender.component"
ditto artifacts/Syllabender.vst3 "$HOME/Library/Audio/Plug-Ins/VST3/Syllabender.vst3"

xattr -dr com.apple.quarantine "$HOME/Applications/Syllabender.app"
xattr -dr com.apple.quarantine "$HOME/Library/Audio/Plug-Ins/Components/Syllabender.component"
xattr -dr com.apple.quarantine "$HOME/Library/Audio/Plug-Ins/VST3/Syllabender.vst3"

codesign --force --deep --sign - "$HOME/Applications/Syllabender.app"
codesign --force --deep --sign - "$HOME/Library/Audio/Plug-Ins/Components/Syllabender.component"
codesign --force --deep --sign - "$HOME/Library/Audio/Plug-Ins/VST3/Syllabender.vst3"
```

Restart Logic Pro after installation. If the Audio Unit does not appear, run `killall -9 AudioComponentRegistrar`, restart Logic, and check Logic Pro → Settings → Plug-in Manager.

Bright Singer is embedded in every application and plug-in bundle and loads by default. The release also includes `VoicePacks/PaperRobot.syllabenderpack`; use **Import** to install that optional procedural example.

## Removal

Move these three specific bundles to Trash:

- `~/Applications/Syllabender.app`
- `~/Library/Audio/Plug-Ins/Components/Syllabender.component`
- `~/Library/Audio/Plug-Ins/VST3/Syllabender.vst3`

Voice packs and settings remain in `~/Library/Application Support/Syllabender/` unless you choose to remove them separately.
