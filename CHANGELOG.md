# Changelog

One section per release, newest first. The release workflow publishes the section whose heading is the release's
version (`## 0.1.0`, the CMake project version; text after the version on that line is ignored) as the GitHub
release text and as the launcher's "what's new". Write it for players: what is new, what was fixed.

## 0.5.1

### Added

- Ten Hammers: Aspect ratio on the display page: the screen's, 4:3, 16:9, 16:10, 21:9 or 32:9.

### Improved

- Ten Hammers: on displays far above 60 Hz a picture costs the processor about half as much, so the rate stays even in busy scenes.

### Fixed

- Ten Hammers with a mouse: the movement cursor and the aim keep up with the hand at the display's own rate, the view no longer
  swings on beside walls after the hand has stopped, a soldier at a window turns with the mouse while a fire sector is chosen,
  the view behind a vehicle is not pulled to its cursor, and a throw keeps its arc while its distance is set.
- The arc of a grenade disappeared when it was aimed far and something stood behind the soldier, and weak throws always went high.

## 0.5.0

### New

- **Full Spectrum Warrior: Ten Hammers** joins the launcher as a second native port, for Linux, Windows, macOS, Android and
  the PlayStation Vita. It installs from the Xbox release (USA, Europe, Germany), the PlayStation 2 release (USA, Europe,
  Germany, Japan, Korea) and the PC version (Steam, or GOG's offline installer). The whole campaign can be played, alone or
  together with a second player from the second mission on, and the eight maps for teams that fight each other.
- Ten Hammers has the first game's comforts: high refresh rates without a faster game, any window size and wide screens,
  sharp fonts, keyboard and mouse, touch, prompts for the controller in use, and menus in English, French, German and
  Italian.
- Ten Hammers online, over LAN, and on one screen for up to four players (not on the Vita). Linux, Windows, Android and
  the Vita play with each other, whichever release each of them has installed.
- Online play over WarriorSpy wants the newest version. When one comes out, a red line in both games' online menus tells how
  long yours may still play (an hour); a running mission is never interrupted. LAN, Ad Hoc and split screen don't ask.
- Ten Hammers has cloud saves: on the PROFILES page L sends the selected profile to your WarriorSpy account and R brings it
  back, with its missions, scores and replays, on every platform. A profile that is replaced is kept as a backup.
- **Full Spectrum Warrior in VR** on the Meta Quest 3 and 3S, as an app of its own (`FSWLauncher-Quest.apk`). You stand in the
  team leader's place and command with your bare hands or the controllers: point and pinch to mark a place, then give the
  Army's own hand signals to send the team there, to fire, to halt or to take cover. The GPS, the radio, the binoculars and the
  rifle are things you take in your hands. An instructor shows every sign in the lessons. Co-op with players on a flat screen
  works, and they see your head and arms move.
- The PC version's OpenXR switch (Settings, Display) starts the same VR mode on a computer. It is experimental: it hasn't been
  tried with a real headset on a computer yet.
- A new start-up film in both games, drawn by the game itself for every screen shape, with the original's sound. The original
  films can be chosen in the options and in the launcher; any key, button or tap skips it.
- Vitas near each other can play without an access point (Multiplayer, Ad Hoc), in both games. This was tried in an emulator
  only, not between two consoles.
- Every console release of the game can be installed: the Japanese and Korean PlayStation 2 discs and the Xbox release
  for Asia (English, Japanese, Korean) join the European and American ones and the PC versions.
- Japanese and Korean: menus on every release; lessons, objectives and subtitles when the installed release has them.
  Japanese subtitles break into lines the way the Japanese disc does.
- With sharp fonts off, Japanese and Korean use the font of the disc.
- WarriorSpy account names and passwords can have small letters: the on-screen keyboard has a key for them (also L1, or
  Shift and Caps Lock on a keyboard). Passwords of existing accounts keep working. Versions 0.1.3 and older cannot type
  a password with small letters.
- On a computer, names, passwords and chat can be typed directly on the keyboard, in any keyboard layout. Ctrl+V pastes,
  Enter confirms, Esc goes back, Delete clears the field and Tab shows the password. The on-screen keyboard still works
  with the arrow keys, the mouse and a controller.
- On Android every text field opens the system's keyboard when you touch it, and stays in sight above it. Passwords are
  not learnt or suggested. On a Steam Deck a click or tap on a field opens Steam's keyboard.
- Android has the same launcher as the computers: its pages, settings, languages and theme, made for fingers, a controller
  or a mouse, on small phones and tablets. It shows what is installed, checks and repairs it, upgrades it with another
  release and has every setting of the game. The installed game, settings and saves of 0.1.x stay.
- On Android the disc image or GOG installer is read where it is, without a copy first: about 1 GB less space is needed.
  An import that was interrupted goes on with REPAIR.
- The Android app updates itself: it looks for a new release at its start (Settings, Updates), shows what is new, downloads
  and checks it and hands it to Android to install. Game, settings and saves stay. Android asks once whether FSWLauncher
  may install apps. 0.1.3 and older have no such check: install this version by hand over the old one, this one time.
- You stay signed in to WarriorSpy: the game signs in by itself at the start and stays connected in the menus and in solo
  missions, without storing your password. If the server or the network is away, it tries again quietly.
- Accounts page (Multiplayer, Online): the accounts used on this device, the last one on top. Switch without typing a
  password, add or create an account, remove one from the device, turn automatic sign-in off.
- Friend requests and game invites show up in the menus and in solo missions. The pause menu has the friends list while
  you are signed in; accepting an invite there asks first.
- Cross-save uses the account you are signed in with.
- On the WarriorSpy website: change your name (capitals and small letters at any time), see the devices that are signed in
  and sign them out. A new password signs out every device.
- New satellite pictures for the main menu, the deploy screens and the map zoom while a mission loads, made from real
  pictures of the same places. They are sharp up to 4K and look like the originals at 4:3; wider screens, up to 32:9, show
  more land and nothing is stretched. The zoom's lines and static reach the edges of the screen too. Display, "Original menu
  textures" brings the old pictures back. The PlayStation Vita has them too, made for its screen.
- PlayStation Vita: missions run at a steady 30 pictures per second. In the big fights it was 10 to 20 before, with the
  data of the PC version most of all. The films run smoothly too: with PC data the introduction came at 25 and the end of
  the last chapter at 10 pictures per second.

### Fixed

- MOUT 1: the line about the sniper on the roof was never spoken, so nothing told you what to do next. MOUT 4: after one of the
  instructor's lines your men could be killed, and the lesson could not go on with a man down.
- Touch: the cursor for air strikes and mortars could not be moved with a finger, and MOUT 1 could not be finished by touch or
  with keyboard and mouse. FACING on the keyboard did nothing in any mission.
- An account sign-in, a profile or the settings are no longer replaced by empty ones when their file can't be read for a moment.
  Saves are written so that a crash or an empty battery leaves the old one whole.
- A lost packet no longer ends the attempt to join a game.
- Online games over a direct connection no longer keep sending each other needless packets, which cost data and could stop the
  game for seconds on a phone or a PS Vita.
- With the PC version's or the Xbox release's data many sounds were too quiet.
- Smoke in front of the sky had hard edges.
- Whoever went on from the last MOUT lesson straight into Chapter 1 had no control there: every button except the pause
  button was dead.
- MOUT 5: once the air strike has destroyed the tank, the teams no longer call out that they are under heavy fire.
- The button that answers a question in the middle of a mission, such as the save point's, no longer turns the current
  team to where the camera looks.
- Android: at a save point a tap on Yes answered No, so nothing was saved. It saves now, and a tap or a mouse click beside
  the buttons no longer answers a question in a mission.
- A right click that closes the pause menu no longer opens the movement cursor, and a click on Resume Game no longer sends the
  team to an open one.
- After a lost mission a click or a tap anywhere restarts it. Fingers had nothing to press there.
- PC version: the pause menu's text is as sharp as the other menus at every resolution. On every version some characters
  that stayed soft (5 in the menus, 1 and J in the HUD and subtitles) are sharp too, and stray dots beside letters are gone.
- Co-op: the sound of the map zoom no longer goes on under the message about the unlocked bonus when Chapter 1 starts for
  the first time, nor under any other message before the mission. In solo games it ends with the zoom, also when the
  mission takes long to load.
- Chapter 3 could not be finished: the last enemies stayed inside the hotel. They come out again, and a save made there
  goes on when you load it. A few enemies, civilians and soldiers of Chapters 4, 5, 7 and 9 had stopped for the same
  reason. Because enemies move differently now, co-op needs this version on both sides.
- A team leader ordered to fire around a corner often left his place at the corner and did not shoot.
- A team that carries somebody stays together: the others no longer run ahead of the man with the casualty.
- A weak grenade throw right behind a low wall goes over it, instead of dropping at the wall.
- Lesson 4 could not be finished: it did not notice that the squad had arrived after the first bounding move.
- Soldiers who are hit bleed as in the original: a red puff and the sound of the hit, stains on the ground and on walls;
  the same for grenades and mortar shells.
- Chapter 4 (the tank at the gate) and Chapter 7 (the last strike) could stay in a scene without end when the team
  leader was firing back as it began. The original game can hang there too; this version does not.
- Chapter 11: the squad could get stuck for good between the crates beside the west tracks.
- Men who fell from a roof or against a wall could sink into the ground, twitch for up to a minute or fall out of the
  level. They come to rest on the ground, and falling men no longer slow the game down.
- At some checkpoints (Chapters 1, 2, 4 and 8) the enemies you had shot were thrown through the air once more, across
  half the level. They stay where they fell.
- Android: the picture stayed black after another app or the lock screen had been in front; only a new start helped.
- PlayStation Vita: after the PS button had been pressed there was no speech and no music until the game was started again.
  They go on now.
- PlayStation Vita: a missed signal between the two audio threads could silence the game and freeze it on closing or
  resuming (seen in the emulator).
- Linux: loading a level needs 20 to 40 MB less memory with Xbox levels, and more memory is given back afterwards.
- The team name over a distant squad was unreadable in Japanese, Korean and Russian.
- On wide screens a thin line of the picture before stood at the left edge during full-screen films.
- Online co-op over the relay ended with "Relay datagram too large" when a game stood still for about half a second
  while its player's microphone was open. Voice chat can no longer end a game; after such a stall it goes on with the
  newest 0.2 seconds of speech instead of playing everything late.
- Launcher: a path typed quickly lost no letter but appeared seconds later; it keeps up now. Inside a hidden folder, such as
  Steam's, BROWSE shows the hidden folders too. The version in the corner is no longer cut off.
- Launcher: the button in brackets takes the first press of A on a controller or of Enter; before, it did only after a
  move with the D-pad or the arrow keys, and after an installation neither did anything until the page was changed.

## 0.1.3

### New

- macOS (Apple Silicon): a native build of the launcher and the game, with the same features as Windows and Linux,
  including PlayStation Vita preparation.
- PlayStation Vita: preparation works from whatever you have installed, with its upgrades: PS2, PC (Steam, GOG) or
  Xbox, plus the PS2 Epilogue 3 upgrade. PC and Xbox installs keep their original audio and movies (Bink and Xbox
  movies are converted); their levels are converted to the PS2 look by default, so they run close to PS2 speed
  (`[vita] pc_look=pc` keeps the full PC look). The Vita page shows where each part comes from.
- PlayStation Vita: faster Chapter 1 and later levels (about 20% at the Vita's standard clocks).
- Smoother animation at high frame rates: soldiers and vehicles move smoothly at 120 / 144 / 240 Hz.
- Split-screen players can each pick their own control profile while sharing the campaign.
- Mouse: separate sensitivity settings and invert Y (Controls). Grenades, smoke, the M203, indirect fire, point fire
  and suppression fire can be aimed and confirmed with the mouse.
- PC game data: the heat shimmer over fires (with the PC art option).
- PlayStation Vita preparation works in the released Linux and Windows launchers: they now include their own movie
  encoder (a separate FFmpeg program with x264, GPL; the launcher itself stays MIT).

### Fixed

- Invert camera (vertical and horizontal) now works on every controller and on Android; the menu shows what is used.
- Every option was checked: settings that did not stick after saving, wrong labels in the rendering menu, keyboard
  binding slots, controller prompts and co-op players' own preferences are fixed; the launcher keeps key bindings
  that contain a semicolon.
- Mouse: aiming frag and smoke grenades no longer has an inverted Y and follows the camera's invert setting.
- Main menu with antialiasing (MSAA) no longer shows glitches.
- Lobby chat no longer hides behind the buttons; Sign Out and Discord are separate rows; a disabled Deploy can no
  longer be selected with a controller.
- PlayStation Vita: no more screeching on the loading screen with PC or Xbox data.
- PlayStation Vita: picking up the wounded driver in Chapter 1 no longer crashes the game (this could also affect
  other platforms).
- PlayStation Vita: joining a friend from the friends list shows the confirmation text and no longer crashes.
- PlayStation Vita: changing chapters with PC or Xbox data no longer runs out of memory.
- WarriorSpy: answered invitations are cleared and the friends list updates when a guest joins or leaves.
- Loading a save made while a soldier carried a casualty: the casualty is no longer selectable and the team no longer
  crashes the game when it moves.
- Loading a save puts the camera back where you saved instead of at the start of the chapter.
- Retry after a lost mission and Redeploy from the pause menu no longer hang or crash (worst in Chapter 2 and on the
  PlayStation Vita).
- Save points: no orders are taken while the radio reply after a save plays, as in the original.
- Chapter 3 intro: the soldiers no longer fly into place and the platoon leader no longer reappears next to the Humvee.

## 0.1.1

### Fixed

- Chapter 1: the game froze (in single player and online) when a team picked up the downed driver while enemies
  attacked. While a soldier lifts and carries a casualty, the rest of his team takes new orders again, as in the
  original, and the carrier makes his carry comments on the way.
- Linux and Windows: low frame rates with smooth motion and in online games with a PlayStation Vita (the frames
  between game steps cost far too much CPU time).
- PC game data: the vehicles' turrets, tracks, wheels and truck covers were missing, and fires showed grey squares.
- Escape (and the Android back button) opens the pause menu again.
- Cross-save Upload / Download closed the game after typing the WarriorSpy account.
- The game could crash when quitting after a mission.

## 0.1.0

The first public release of the native Full Spectrum Warrior port and its launcher.

### New

- The launcher installs the game from your own copy: the PS2 disc image (Europe or USA), the Xbox disc image, the PC
  game folder or the GOG offline installer. Other releases you own can upgrade the one install (UPGRADE WITH...).
- The native port runs the PS2 version's game with a Vulkan renderer, high frame rates without a faster game, widescreen
  and the PC version's look options.
- Online and LAN co-op through the WarriorSpy server, and ad hoc co-op on the PlayStation Vita.
- PlayStation Vita: the launcher prepares the game data; install `FSWPORT01.vpk` with VitaShell.
- Android: the app installs the game from your disc image or GOG installer.
- The Linux AppImage and the Windows portable launcher check for new releases at start and update themselves
  (Settings > Updates; the check can be turned off).
