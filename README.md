# SixM launcher

The Windows launcher: it finds your game, signs you in, shows servers, installs what a server needs and starts the game with SixM.
The same tree holds the UI library it is made with and the pages that run in the game.

SixM is a community project. It is not made, approved or supported by Rockstar Games or Take-Two Interactive.
This repository contains no game files and no lists copied out of the game. We do not provide the game.

## Where do I start?

| I want to | Go to |
| --- | --- |
| **Play** | Nothing here to build. Get the launcher from <https://sixm.win/download> |
| Build the launcher | [BUILDING](BUILDING.md) |
| Change something in it | [Where things are](docs/README.md#where-things-are-in-the-launcher) |
| Make a page that shows in the game | [Developer guide](docs/ui/DEVELOPER_SDK.md) |
| Run a server or write a game mode | The [**SixM**](https://github.com/PlaySixM/SixM) repository |
| Find any other guide | [All guides](docs/README.md) |

## What is here

| Folder | What it is |
| --- | --- |
| `examples/ui/launcher/` | The launcher: C++ behind, a web page in front (`launcher_ui/`) |
| `src/ui/` | The UI library: pages in WebView2 or CEF, with a checked bridge to C++ |
| `examples/ui/resources/` | Pages that run in the game |
| `docs/ui/` | How the UI library is built and how to use it |

Not here, on purpose: the logo and banner, and the pictures and lists of the game's people. Without them the launcher shows no
picture, and its Character page says that you choose your character in the game.

## Official SixM and your own copy

The code is open. The official services are not part of it.

| Official, run by the SixM project | Yours to run |
| --- | --- |
| Accounts and sign-in | Your own account service, or development sign-in on your own PC |
| The server list on [sixm.win](https://sixm.win) | Your own list (`sixm-directory`), or joining by address |
| Updates, signed with our key | Your own downloads, signed with your own key |
| The servers called SixM Online and SixM Mod Menu | Any number of your own servers |
| The name and the logo | Your own name and logo |

What you build yourself is a **community build**. All service addresses are empty, so it signs nobody in with us, asks us for no
server list and takes no updates from us. Fill in your own in [`service.json`](examples/ui/launcher/service.json); [BUILDING](BUILDING.md) explains each field.
If you share a build, give it your own name and logo.

Get official SixM only from <https://sixm.win>.

Third-party parts: [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

Help out: [CONTRIBUTING](CONTRIBUTING.md). A security problem: [SECURITY](SECURITY.md).

## Licence

Copyright (c) 2026 the SixM contributors. The code is under the [Mozilla Public License 2.0](LICENSE): use it, change it, share it, and keep
changes to these files open. Everything in `examples/ui/resources` is under the [MIT licence](examples/ui/resources/LICENSE), so you can do what you like with it. Parts from others keep their own licence.

The licences do not cover the name and logo: [TRADEMARK](TRADEMARK.md).
