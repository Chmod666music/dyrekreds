# Final stability round — 9 December 2026

Candidate baseline: `408416aab741fcd6c5ae42155995911178447b30` (Beta 15 source
plus README changes). Target after validation: v1.0.0 stable.
This branch does not tag or publish a release.

## Fixed in this round

Sample and Scala tuning popup/file-chooser callbacks captured the editor through
a raw pointer. A delayed result after the host destroys the editor could access
a deleted window. Both paths now use JUCE Component::SafePointer and popup
options watch editor deletion. Live-window behavior and DSP are unchanged.

The CMake default had also regressed to macOS 11 for both slices even though
README advertises Intel Catalina support. Restore the Intel 10.15 deployment
target (Clang raises arm64 to its platform minimum) and check the actual Mach-O
minimums in CI so a future universal build cannot silently drop Catalina.

## Existing evidence

The baseline Build workflow passed on Linux, Windows and macOS. Its checks
include DSP/state/sample/editor tests, VST3 pluginval at strictness 10, and macOS
AU validation. The Beta 15 documentation describes signed/notarized Mac packages.
These checks do not replace the exact real-host cases below.

## Remaining host checks

- [ ] Issue #3: MacBook Air M3 / Bitwig — VST3 installs without the damaged-file
      warning; CLAP opens fully visible; granular knobs and waveform position
      respond. The August thread has a proposed fix but no tester confirmation.
- [ ] Sample and tuning menus: open, select and cancel normally; close the editor
      while a menu/file chooser is open, then reopen. Also remove the plugin or
      close the project while the dialog is open. No delayed action may access
      the old editor.
- [ ] WAV/AIFF/MP3 import and drag/drop; zoom/pan, Start/End, sample stretching,
      Granular and Freeze; repeat file changes while notes are held.
- [ ] Embedded-sample preset and project recall after moving the original file.
- [ ] Multiple instances, resize and reopen, automation and MIDI note release.
- [ ] Test the actual signed Mac package through normal Gatekeeper handling;
      include Intel/macOS Catalina compatibility if retaining the README claim.
- [ ] Record candidate SHA, OS/CPU, DAW/version, format, result and reproduction
      details for any failure. Confirm current CI is green before promotion.

Keep the current sound engine, plugin IDs and parameter IDs stable. Update
release version and public download links only after candidate validation.

## Windows Bitwig feedback — 9 December 2026

Jon tested both CLAP and VST3 in the current Bitwig on Sandra's Windows PC
(exact Bitwig/Windows version not recorded). Both plugins load and restore the
sample after saving, closing and reopening the project. Window sizes do not
reliably restore: Dyrekreds loses one of two instances' sizes; DrumCloud also
loses size when only reopening its editor within the same session.

The follow-up candidate fixes size persistence/restore and needs the same
Windows Bitwig test repeated with two differently sized instances, for each
format, both within one session and after a full host restart.
