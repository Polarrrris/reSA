# 2026-12-29: Wheels and arrows in the pictures between steps (issues 2 and 3)

**Done.**
- The pictures between steps turn a wheel with a conversion of their own, `RotationBetween.h`, which keeps a part's size
  and mirroring.
- The arrow over a blip's target is placed over the target's place in each picture (`CRadar::GetArrowPlace`,
  `C3dMarker::HangOver`).
- The release notes no longer say that GitHub built the packages: this repository's are built by hand.

**Learned.**
- PC's `CQuaternion::Set` takes a difference where a sum belongs, in the branch for a turn mostly about Y. Only the wheels
  on the driver's side get there. Scaled wheels weren't turned between steps at all when the turn was big.
- The end of each picture put the arrow's old place back over the one just worked out, so it moved once a step.

**Decided.** `CQuaternion::Set` itself stays as it is: the game's own logic uses it, and it is PC's behaviour.

**Checked.** Linux x86-64: all 21 unit tests, `rotation_between` among them. An arrow over moving cars, about 1,600
pictures with the car in view: at the car's place in all but 9. Those 9 are in the first step of an arrow that is new or
has just gone to another car. Before, it was 0.39 m off in the median. Windows: only compiled.
