# Third-party notices

What in this source tree comes from other projects, and what the build downloads.

## In this source tree

| Files | From | Licence |
|---|---|---|
| `examples/ui/launcher/ps_mic.hpp` | written after Kerosene's `src/pads.cpp` (https://github.com/ACDevkit/Kerosene): how a DualSense reports its microphone button | MIT, text below |

Everything else is SixM's own work. The names of other projects (game ports, mod loaders) in the launcher's lists only say
what the launcher works with; SixM is not connected with them.

## Downloaded by the build, not in this source tree

| Component | Licence | Used for |
|---|---|---|
| Microsoft WebView2 SDK | BSD-3-Clause style licence of Microsoft, in the package | shows the launcher's pages |
| Chromium Embedded Framework (option `MSIX_UI_WITH_CEF`) | BSD-3-Clause, and Chromium's own notices (`LICENSE.txt`, `CREDITS.html` in the package) | draws pages inside the game |

Ship their licence files with every binary that contains them.

## Kerosene

```text
MIT License

Copyright (c) 2026 ACDevkit and the Kerosene contributors (https://github.com/ACDevkit/Kerosene, https://kerosene.gg)

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```
