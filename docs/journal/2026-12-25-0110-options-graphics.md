# Options: Graphics and Other on the first page, and the pad's B goes back

Asked for: the graphics settings weren't to be as deep as Display Setup > Advanced, nor Other inside Display Setup, and
B was to go back in the menus.

- PC's menu: Options has Graphics (PC's Advanced page, 27) and Other (47) between Display Setup and Language. Display
  Setup has neither now. Graphics has its own Restore Defaults (the page 48, which only the PlayStation 2 style used),
  and Display Setup's resets Display Setup's rows alone. Graphics has twelve entries, so its rows are 26 apart from 100;
  the Draw Distance slider follows its row. The PlayStation 2 style is as it was: both pages are right under its Display tab.
- `PadBackJustUp` (Frontend.cpp): Triangle (Y), as before, or Circle (B), on release. On the pause menu itself it goes
  back to the game, as Escape and Start do. The release of a button just bound to a control doesn't leave the list.
- The map's target was on Circle; it's on Square (X) now.

Checked with the test pad's buttons on Linux, both menu styles: every new page, back from each to the row it came from,
the target on the map, binding an action to B, and leaving the pause menu without the player firing. arm64 builds. Not
checked: Windows and macOS.
