# Building the launcher

Windows x64, Visual Studio 2022 with the C++ workload, CMake 3.25 or newer. Node.js is used by the page tests only. In the "x64 Native
Tools" prompt, in this folder:

```bat
cmake -S src\ui -B build\ui -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build\ui --target sixm_launcher
```

This fetches Microsoft's WebView2 SDK and checks its hash. `build\ui\bin\Release\sixm_launcher.exe` starts as a community build: it has no accounts,
no server list and no updates until you fill in `service.json`.

To let players use it, put the SixM client and the in-game part beside it; they come from the SixM tree.

`cmake --build build\ui` builds everything, with the UI library's tests. Some of those open windows.

## Your services: `examples/ui/launcher/service.json`

Empty means off. Change it, or keep your own file elsewhere and configure with `-DSIXM_LAUNCHER_SERVICE_FILE=<file>`. Never fill in the
addresses of the official SixM.

| Field | What it is |
| --- | --- |
| `product`, `folder`, `accounts`, `website` | The same as in the SixM tree's `service.json` |
| `accounts_staging`, `website_staging` | A second pair for testing |
| `chat` | Your chat server, for the Help page |
| `source_repository` | Where your build's source is |
| `update_feed` | Your own signed update feed. Empty: the launcher never looks for updates |
| `phone_market` | Leave it empty |
| `port_pages` | Release pages of the PC ports the launcher names, as links. Empty: names without links |
| `official_server` | One server shown first: name, host, port and key pin |
| `starting_saves` | Story saves you may share, each with its SHA-256 |

`-DSIXM_LAUNCHER_ICON=<file.ico>` gives it your icon. Put your own pictures into `launcher_ui/brand/`.
