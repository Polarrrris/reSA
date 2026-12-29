# Frame steps: the game at 30, the picture at the display's rate

PC runs one step of the whole game (`CTimer::Update`, `CGame::Process`, the render list) for every picture, so the
picture rate is also the game's: physics, animation blending, spawning and the scripts all depend on it. Here the two are
apart (`src/Game/Core/FrameSteps.h`):

- **The game runs 30 steps a second**, the rate it was made for, whatever the picture rate is.
- **Every picture is drawn between the last two steps.** Nothing of the game runs for it.

The menu's **Frame Rate** (`sa.ini`'s `[Display] FrameRate`, [settings.md](settings.md)) is the picture rate: 30, 40, 60,
90, 120, 140, 300 or Unlimited. It took the place of PC's Frame Limiter, which set the game's own rate.

## A frame

`Idle` (Main.cpp) asks `CFrameSteps::BeginFrame` whether a step is due:

1. In a step, the game runs as PC's frame did, up to the render list. `BeginScene` widens the scan by the last step's
   view, and `EndStep` records where everything drawn is.
2. In every frame, a `CFrameSteps::CPicture` lives while the scene is drawn. Its constructor puts the clock, the camera and
   what moves to the picture's time, its destructor puts the step's values back, exactly. So the next step starts from what
   the last one left, and the game never sees a picture's values.

The picture is up to one step (33 ms) behind the game, since both steps around it have to be known.

## A machine that can't draw 30 pictures a second

There's nothing to draw between the steps then, and the delay would only cost response. When pictures take longer than a
step on average, the delay glides to 0 and each picture runs a step as long as the time that passed, as PC does. When
they're faster again (30 ms, so it doesn't change to and fro) it glides back.

## What is placed between the steps

| what | how |
|---|---|
| entities: vehicles, peds, objects | their matrices, and each frame and bone under them |
| the camera | its matrix and field of view, except over a cut |
| particles | moved back along their velocity to the picture's time |
| shadows, bright lights, point lights stored each step | they follow the entity that stored them |
| the arrows over blips' targets | over the target's place, with the bob of the picture's time |
| coronas, other 3D markers, streaks, the crosshair, search lights, birds, ropes, water cannons, glass, broken pieces | the points or the matrix they're drawn from |
| the clock (`CTimer`) | the picture's time, so water, clouds and texture animations that follow the clock are smooth too |

Something that appeared in the last step, or moved too far for one, is drawn where the step has it.

The render queues that drawing empties (the alpha lists and others) are kept and put back for a step's second picture.

## Adding something that moves

If a new effect is drawn from places the game changes in a step, register them in FrameSteps.cpp (`AddPoint`,
`AddPointsOfMatrix`). Without that it's right, but moves 30 times a second. Code that runs while drawing must not
change the game's state by the frame: ask `CFrameSteps::IsRepeat()`.

## Tests

`port/linux/tests/rotation_between.cpp` checks the turn between two steps' matrices. `port/linux/tests/user_settings.cpp`
checks the setting and the conversion of an old `sa.ini`. A test pad file's
`screenshots <n> <file-%d.ppm>` writes the next n pictures one after the other, to compare neighbours.
