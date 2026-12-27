![Clean Login — C++, Dear ImGui, DirectX 11](assets/banner.png)

A minimal native Windows login built with C++, Dear ImGui, and DirectX 11. A compact black interface with animated particles, matching username and password fields, and smooth window dragging.

![Clean Login preview](assets/login.gif)

## Download

Download the Windows x64 ZIP from [GitHub Releases](https://github.com/sloppatore/clean-login/releases), extract it, and run `clean-login.exe` with the bundled `fonts` folder next to it.

## Build

Requires Git, MSVC C++ Build Tools, and a Windows SDK. The build script downloads Dear ImGui on its first run.

```powershell
.\build.ps1
.\build\clean-login.exe
```

## Demo

Sign in with username `demo` and password `cleanui-demo`. Authentication uses local sample credentials. Press **Continue** to confirm the demo action, or **Escape** to return to the login.

The app source is in [main.cpp](main.cpp). Inter is bundled with its [font license](fonts/Inter-OFL.txt).

## License and security

[MIT license](LICENSE) · [Security policy](SECURITY.md)
