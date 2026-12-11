# Photo Mode Free Look

Standalone Windows mod for CNF-Larp Fast runner `44fb4ac76` with the Xbox Series X `1.0.2.1` game build. Open **Photo Studio** from the pause menu during free roam.

## Install

1. Close CNF-Larp.
2. Download `Photo-Mode-Free-Look-v1.0.0-Windows-x64.zip` from Releases.
3. Extract it into your CNF-Larp folder, beside `bin` and `options.ini`. The mod should be at `mods/PhotoModeFreeLook.dll`.
4. Start the game with your usual launcher. The runner loads the DLL automatically when mods are enabled.
5. In free roam, pause the game and open **Photo Studio**.

The camera mod works standalone. If your custom launcher sets `LARP_NO_MODS=1`, enable mods in that launcher. For a PowerShell launcher that disables mods by default, add this just before it starts the runner:

```powershell
Remove-Item Env:LARP_NO_MODS -ErrorAction SilentlyContinue
```

## Controller

| Control | Action |
| --- | --- |
| Right stick | Look around from the current camera position |
| Left stick | Travel forward, backward, or sideways relative to the camera |
| RT / LT | Raise / lower the camera |
| Y | Hide or show the Photo Studio interface |
| D-pad Up / Down, interface hidden | Zoom in / out |
| D-pad Left / Right, interface hidden | Roll the camera left / right |
| D-pad, interface visible | Navigate and adjust native settings |
| Click left stick | Reset the camera |
| Hold A | Native Photo Studio Save Photo action |

Photo Studio displays its stock controller hints. Use the bindings above for the free camera.

## Screenshots

Photo Studio's Save Photo action uses the Xbox capture service. CNF-Larp Fast runner `44fb4ac76` returns unsupported for that call. Use Xbox Game Bar to save screenshots.

## Remove

Close the game and remove `mods/PhotoModeFreeLook.dll`.

The native game build is checked at startup. See `mods/PhotoModeFreeLook.log` for the result.

## Build from source

Use Visual Studio with Desktop development with C++ and CMake 3.24 or newer. Run these commands from the repository root.

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

The release DLL is generated at `build/Release/PhotoModeFreeLook.dll`. To install a local build, copy the DLL into the CNF-Larp `mods` folder.

## License

The standalone mod source are available under the [MIT License](LICENSE). CNF-Larp and the game are separate dependencies. Obtain both separately.
