# Guides of the launcher and the UI library

| I want to | Read |
| --- | --- |
| **Make a page that shows in the game** | [Developer guide](ui/DEVELOPER_SDK.md), then copy from [`examples/ui/resources`](../examples/ui/resources) |
| Look up a JavaScript function | [API reference](ui/SDK_API_REFERENCE.md) |
| Use our buttons, icons and controller navigation | [UI kit](ui/UI_KIT.md) |
| Find out why a page does not work | [Troubleshooting](ui/SDK_TROUBLESHOOTING.md) |
| Keep a page safe | [Security for page authors](ui/SDK_SECURITY.md) |
| **Change the library itself** | [Architecture](ui/UI_ARCHITECTURE.md), [bridge protocol](ui/BRIDGE_PROTOCOL.md), [security model](ui/UI_SECURITY.md) |
| **Build the launcher** | [BUILDING](../BUILDING.md) |

How a page talks to a Lua script on the server is in the SixM repository: `docs/developers/UI_RESOURCES_GUIDE.md`.

## Where things are in the launcher

All of it is in `examples/ui/launcher/`.

| To change | Open |
| --- | --- |
| What the window shows | `launcher_ui/`: `index.html`, `launcher.css`, `app.js`. Plain HTML, CSS and JavaScript |
| What a button does | `backend.cpp`: every call the page makes ends there |
| The window, the start, the tray | `main.cpp`, `startup_guard.hpp` |
| Which PC ports of the game are recognised | `host_catalog.cpp` |
| Finding the game folder | `install_discovery.hpp`, `folder_checks.hpp`, `folder_hint.hpp` |
| Signing in | `account_store.hpp`, `connection_check.hpp`, and the account part of `backend.cpp` |
| Graphics settings and the graphics card | `graphics.cpp`, `gpu_choice.cpp` |
| Hosting a world from the launcher | `hosting.cpp`, `menu_policy.cpp` |
| Mods | `mods.cpp` |
| Addresses and names of your own build | `service.json`, read by `service.cmake` |

The `.hpp` files with rules in them have tests in `tests/`. A good first change is there or in `launcher_ui/`.
