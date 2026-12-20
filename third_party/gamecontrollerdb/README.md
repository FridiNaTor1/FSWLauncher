# SDL_GameControllerDB

`gamecontrollerdb.txt` is an unmodified copy of the community controller mapping database (copied from SafeHouse's
`Libraries/gamecontrollerdb/`). The `fsw` runtime embeds it and passes it to `SDL_GameControllerAddMappingsFromRW`
(`engine/platform/pad.cpp`) so pads SDL's built-in table does not know are still game controllers.

- Source: https://github.com/mdqinc/SDL_GameControllerDB
- Commit: `c0f11d40b91f57853ce9714c703e119d8243f91c` (2026-11-09)
- sha256: `a2299ef257b68c62b9fcce39fc59b5fb3a5a7068214f766a96c21595b55a11c3`
- License: zlib, see `licenses/sdl-gamecontrollerdb/LICENSE.txt`
