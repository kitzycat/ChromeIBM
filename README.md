<div align="center">

<img src=".github/assets/logo.png" alt="ChromeIBM" width="600">

Manual DLL mapping and native Chrome automation for Windows x64

[![License](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)
[![Build](https://github.com/kitzycat/ChromeIBM/actions/workflows/build.yml/badge.svg)](https://github.com/kitzycat/ChromeIBM/actions/workflows/build.yml)
![C++](https://img.shields.io/badge/C%2B%2B-23-00599C)
![Chrome](https://img.shields.io/badge/Chrome-158.0.8127-4285F4?logo=googlechrome&logoColor=white)

</div>

## What it does

- Manually maps DLLs into chrome (or other) processes.
- Runs inside Chrome to read and edit web pages: DOM, CSS, canvas, script, input.
- Fully internal.

## Binaries

| File | Size | Use |
|---|---|---|
| `ibm-inject.exe` | 7 KB | Manual mapper |
| `dom-session.dll` | 37 KB | chrometools |
| `domctl.exe` | 7 KB | Command-line client |

All binaries import `kernel32.dll` only.

## Build

Requires Clang with lld, CMake 3.29+, Ninja and the Windows SDK.

```powershell
cmake --preset release
cmake --build --preset release
```

Output: `build/release/`.

## Manual mapping

```powershell
.\build\release\ibm-inject.exe <process.exe | pid> <module.dll>
```

- Targets must be x64.
- Does not support TLS or delayed imports.
- Supports both PIDs and process names.

## Library

```cpp
#include <ibm/ibm.hpp>

auto exe = ibm::mem::module();
auto hit = ibm::mem::find_pattern(exe, "48 8B 05 ? ? ? ? 48 85 C0");
auto glob = ibm::mem::resolve_rel(hit, 3, 7);
uint8_t saved[5];
ibm::mem::nop(hit, 5, saved);
ibm::mem::patch(hit, saved, sizeof(saved));
```

```cmake
add_subdirectory(ChromeIBM)
ibm_add_module(my_module src/dllmain.cpp)
ibm_add_executable(my_tool src/main.cpp)
```

Set `IBM_BUILD_INJECTOR` or `IBM_BUILD_CHROMETOOLS` to `OFF` to skip.

### Dependencies
The bundled binaries use a small custom runtime and do not require the standard CRT.

## Chrome Usage

Inject `dom-session.dll` into the Chrome browser process.

```powershell
.\build\release\ibm-inject.exe <browser-pid> .\build\release\dom-session.dll
.\build\release\domctl.exe <browser-pid> list
```

`list` returns a PID and document ID for every open page.

```powershell
.\build\release\domctl.exe <browser-pid> <renderer-pid> <document-id> query 'h1'
.\build\release\domctl.exe <browser-pid> <renderer-pid> <document-id> set-text 'h1' '' 'Hello'
.\build\release\domctl.exe <browser-pid> <renderer-pid> <document-id> click 'button#submit'
.\build\release\domctl.exe <browser-pid> <renderer-pid> <document-id> script '' '' 'document.title'
```

```text
domctl <browser-pid> <renderer-pid> <document-id> <operation> <selector> [name] [data] [flags] [node] [other] [n0..n7]
```

- Selectors search open and closed shadow roots.
- `script` runs JavaScript on the current page.
- Input flags: bits 0 to 3 are Shift, Ctrl, Alt and Meta; bits 8 and 9 select the mouse button; bit 12 requests a double click.

`watch` applies to every page whose URL matches a glob:

```powershell
.\build\release\domctl.exe <browser-pid> watch 1 stylesheet 'https://example.com/*' '' 'dark' 'body{background:#101626!important}'
.\build\release\domctl.exe <browser-pid> unwatch 1
.\build\release\domctl.exe <browser-pid> stop
```

From C++, fill in an `ibm::dom::packet` and call `ibm::dom::client{browser_pid}.send(packet)`.

### Supported Chrome builds

`158.0.8127.89` and `158.0.8127.108` on Windows x64.

Adding a Chrome build requires its PDB:

```powershell
python chrometools/chrome_dom_gen.py 'C:\path\to\chrome.dll' 'C:\path\to\chrome.dll.pdb' chrometools/chrome_dom_data.hpp
```

## Todo

- Signatures will be added in a future commit.
- You can only run one command at a time, multiple will be supported later.

For use on software you own or are authorized to modify.

## License

[MIT](LICENSE)
