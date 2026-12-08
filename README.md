# PhoneVerb

## Build
Needs CMake 3.22+, Git, and Visual Studio 2022 (Windows) or Xcode (Mac).

    cmake -B build
    cmake --build build --config Release

The plugin lands in build/PhoneVerb_artefacts/Release/VST3/PhoneVerb.vst3
Copy it to:
- Windows: C:\Program Files\Common Files\VST3
- Mac: ~/Library/Audio/Plug-Ins/VST3

Then rescan plugins in your DAW.

No compiler? Upload this folder (including .github) to a GitHub repo,
open the Actions tab, and download the finished build.

## Use
- Click the caller name to rename it. "Choose caller photo" sets the picture.
- Answer: wet knob. Decline: dry knob. Hang up: back to the call screen.
