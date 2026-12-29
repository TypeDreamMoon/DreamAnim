# DreamAnim

Animation Blueprints and Control Rigs written as text, for Unreal Engine 5.8.

### Cornering and ground contact

```text
Output = {
    Locomotion;
    Inertialization();
    DreamCornering(Bank = Self.Bank, LookYaw = Self.LookYaw, ChestYaw = Self.ChestYaw);
    DreamFootContact(AnkleHeight = 12.0, BallHeight = 2.0, StrideScale = Self.StrideScale,
        LateralShift = Self.ShiftCm, SwingYaw = Self.FootYaw);
};
```

The two nodes work independently. Bind the example properties to the corresponding
fields on your animation instance. DreamCornering consumes filtered actor-space
angles in degrees. Positive Bank leans to the right. LookYaw and ChestYaw are
the intended heading offsets for the neck and chest, respectively. Load adds
forward pitch, ArmLag delays shoulder rotation. Avoid applying the turn twice
when an authored pivot already owns it. The node applies additive rotations to
the configured spine, neck and upper arm bones, leaving the root untouched.
DA_Bank and DA_LeadYaw expose the applied controls for drawing diagnostics.

On DreamFootContact, LateralShift transfers weight towards actor right (cm),
and SwingYaw turns the unplanted foot trajectory around the hips (degrees).
Both are zero by default. A planted foot keeps its anchor while the hips move.
Check the leg's reach and correction budget when tuning sharper turns.

When mixing authored left and right arcs with procedural cornering, the
optional DA_BakedBank, DA_BakedLook, DA_BakedChest and DA_BakedLoad curves
give the signed rotation already in the clips (degrees). DA_BakedShift uses cm.
The solver subtracts only the part in the same direction as the request, up
to its magnitude. DA_ResidualBank reports the remaining additive bank.
Unmarked straight runs retain the full procedural response.

Use optional DA_PlantL or DA_PlantR on an authored stop to extend an existing
contact during the entry blend. End the curve as the other foot takes weight.
A plant temporarily allows up to twice the ordinary correction distance,
shifts the hips towards a trailing support and eases back into the release.
It cannot acquire a foot high in the air. DA_SwingL/R still override a plant.
During this catch, the solver softens extension at speed and limits abrupt
knee flexion on the recovering leg. Step limits retain priority. A toe already
lifting above PlantHeight cannot inherit an extended hold on entry.

Transfer is an optional input for low foot exchanges. Set it to 0.5 during a
shuffle or a walking stop to limit a near-floor jump between the previous ankle
and a new pin. Use 1.0 while accelerating out of a stop to unwind a trailing
anchor over several updates. Zero preserves ordinary contacts. Moving bases
retain their own local anchors. An optional DA_Stair curve identifies signed
stair motion (negative descending, positive ascending). A fast descent biases
the hips down and reserves knee flexion before impact. Compression ramps
over time and toe-off retains clearance over the departing tread.

Enable Settle only for a walking stop from an established cycle. The solver
chooses the closing foot from support and forward separation, rolls the
support heel down and then completes two short transfers over 0.44 s.
Keep the flag high through that window, clearing it on interruption.
It requires level static ground and speed at or below 210 cm/s. Moving
bases and steps retain ordinary foot contact. Neither transfer moves
the capsule.

### Optional Control Rig handoff

Set `RigSolve` only on a graph where the next node runs a Control Rig
with a `DreamGroundPelvis` unit followed by two `DreamGroundLeg` units
(left, then right). Configure the hip, spine, chest and leg keys in the
rig. Use its input pose and allow pose attributes to pass through.
The planner puts the hip shift, balance rotation, pole positions and
ankle targets on the current pose's root as transform attributes. The
units solve the joints in component space during Forward Solve. They
do nothing without those attributes. Disable this path in a test session
with `a.DreamAnim.GroundRig 0` to use the inline solver on the original pose.
Optionally add the curve `DA_RigSolved` to the rig hierarchy to mark the
right-leg solve. The executable units require ControlRig and RigVM.

On this path, supply left and right time to strike in `LandingTimes.X/Y`
(seconds) and the nominal forward strike lead in Z (cm). Z = 0 disables
the cadence probe. The game thread samples the preceding clock advanced
by one update. On slow steps a positive predicted rise contributes
clearance to the free foot. On moving bases each contact keeps its own
surface transform. A moving primitive cannot start carrying an actor
standing on the stationary landing.

For short step cycles, author `DA_ShortStride` at 1 on all samples
including their level approach, and fade it with the pose. On a rig
graph this enables a shoe clearance allowance during uphill swing and
a short knee extension reserve at push-off, timed by `LandingTimes`.
Positive `Transfer` below 0.75 also rolls off the old forefoot anchor
on level ground during the launch. Leave the curve absent on normal
long strides. Horizontal speed and camera motion stay with the host.

For a stable stop or idle, enable `Resting` and supply `StandLeft` and
`StandRight` as the nominal ankle offsets in cm along character forward
and right. Zero uses the animation. The planner compares the heel, ball
and toe footprint against a tread, searches up to 18 cm along the facing
direction, then latches each landing in surface space. `SoleMargins`
controls the rear margin, toe overhang and half-width. `StanceRange`
bounds the extra pelvic reach on split levels. No valid patch falls back
to ordinary contact. This is a finite set of sole samples, not mesh collision.

Put the node after the state machine and inertial blends. It expects an upright
character, centimetre units, a pelvis above a thigh / calf / ankle chain, and a
ball bone directly under each ankle. Configure bone names and measure ankle and
ball centres above the shoe sole in the reference pose. Set SoleDepth to the
mesh-origin offset above the floor. A zero Weight bypasses the solver.

The game thread probes walkable surfaces below the feet with Visibility
traces. Pose evaluation scales horizontal stride about the pelvis, anchors the
active heel or ball in world space, corrects height and slope, and solves the
legs without stretching. The solver limits pelvis travel and releases contacts
on lift-off, fast discontinuities and loss of ground.

CharacterMovement carries the capsule. Its current base provides one horizontal
reference frame, while each shoe traces its own floor height and normal. A
passing tread cannot tow a foot off a stationary landing. When the base changes,
the solver rebinds each loaded pin at its previous world point. PreUpdate copies
the base transform on the game thread. Evaluation never reads the component.

SoftKneeDegrees reserves a bend near extension. The solver limits changes in
flexion as the foot crosses a stair lip and filters the pelvis correction
separately from the lateral contact. A value of zero disables the soft knee
constraint. Compare flexion over consecutive frames in addition to horizontal
lock error. A stationary pin can still produce an unstable knee.

Set LookAheadSeconds to preview upcoming treads (default 0.20 s, capped at 90 cm).
The node checks both ends of the shoe, refines reachable tread edges and uses
MaxStepHeight and ToeClearance to guide the swing. A second reach check protects
the heel if leg extension pulled it back over a lip. A zero horizon disables
the extra probes. The profiles use additional game-thread traces, so limit
their use for distant characters. They approximate the sole with two points.
Rigid vertical lifts are the tested moving-base case. Deforming supports,
network prediction, and characters with arbitrary gravity need separate testing.

For low shuffles and pivots, animate `DA_SwingL` or `DA_SwingR` above 0.35 during
intentional travel. The optional output curves `DA_LockL/R`, `DA_ToeL/R`,
`DA_BeforeL/R`, `DA_AfterL/R` and `DA_Pelvis` expose contact weight, pivot,
horizontal offsets from the pin before and after the solve (cm), and pelvis Z.
Measure the final socket positions across frames separately when checking slip.

For each side, DA_BaseL/R signals a movable hit. DA_StepL/R and DA_LeadL/R
report the signed height and forward distance of a predicted change.
DA_LiftL/R is the smoothed anticipatory adjustment before final clearance limits.

All logic stays in the C++ anim instance a Blueprint derives from. The anim graph, its state machines,
cached poses, layers and linked graphs are written in `.dab` files. A file only reads C++ state and calls
C++ functions; the build writes whatever Blueprint glue that needs. The text is the source of truth: a
build turns it into an ordinary Animation Blueprint, and each later build replaces that Blueprint's
graphs with what the text says.

| File | Document | Builds |
|---|---|---|
| `.dab` | `AnimBlueprint(...)` | an Animation Blueprint |
| `.dai` | `AnimLayerInterface(...)` | an Animation Layer Interface |
| `.dat` | `AnimTemplates(...)` | nothing; a library of templates other files include |
| `.dcr` | `ControlRig(...)` | a Control Rig; see [Control Rigs](#control-rigs) |

## Example

ALS-Refactored's head Blueprint, complete:

```dab
AnimBlueprint(Name="ALS/Character/AnimationInstances/AB_Als_Head", Root="Plugin.ALS")
{
    Settings = {
        Parent                                = AlsLinkedAnimationInstance;
        Skeleton                              = SK_Als;
        bEnableLinkedAnimLayerInstanceSharing = true;
    }

    Aliases = { Main = Self.GetParent(); }

    Graph = {
        Additive = {
            BlendSpaceEvaluator(
                BlendSpace     = BS_Als_Look,
                NormalizedTime = Main.HeadState.YawAmount,
                X              = Main.HeadState.PitchAngle
            );
            Call(Self.RefreshHead);
            Call(Self.InitializeHead, On = BecomeRelevant);
        };

        Output = ApplyMeshSpaceAdditive(
            AlphaBoolBlend = (BlendOption = Linear),
            Alpha          = Main.ViewState.HeadBlendAmount,
            Base           = Input("View Input"),
            Additive       = Additive
        );
    }
}
```

`Main.HeadState.YawAmount` binds a pin to C++ state. `Call(...)` calls a C++ function while the graph
runs. `Additive` is a named pose: a stack of three nodes.

## Control Rigs

A `.dcr` file is the source of a Control Rig. It works beside `.dab` files and uses the same header, blocks,
comments, `#include` and templates, but it has a different job: a Control Rig's graph is its logic, so the
logic stays in the text. The bodies of events and functions are code. Each call is a node, each statement a
node on the execute chain, and `let` names a node so that many places read it.

```dcr
ControlRig(Name="Rigs/CR_Example", Root="Game")
{
    Variables = {
        double Speed = 1;
        RigElementKey Target [ Public ];
    }

    Function Scale(double Value, double Factor = 2) -> (double Result) = Value * Factor;

    Event Forward
    {
        let Doubled = Scale(Speed);
        Speed = Doubled + Doubled;
        if (Speed > 10)
        {
            Speed = 10;
        }
        SetTransform(Item = Target, Value = (Translation = (Z = Speed)));
    }
}
```

The file has sections for the settings, the hierarchy (bones, nulls, controls, curves, connectors and sockets,
or `Import` of a mesh), the variables, the events and the functions. A build makes the Control Rig asset, or
rebuilds it in place, and compiles it. An existing Control Rig becomes text with **Write as DreamAnim Text** in
the Content Browser or `Tools/dab.ps1 decompile`. See [ControlRig.md](Docs/ControlRig.md) for the language and
[Decompiling.md](Docs/Decompiling.md#writing-control-rigs-as-text) for turning a rig into text.

## Status

Measured by the automated tests against ALS-Refactored:

- All 26 of its Animation Blueprints (25 Blueprints and the layer interface) decompile, check, and
  regenerate to the same model.
- A character built entirely from regenerated Blueprints moves bone for bone like the original over a
  420-frame script: every bone, every frame, within 0.01 cm and 0.01 degrees.
- Animation sets swap at run time. A running instance takes the new set's animations at its next update,
  and gives the first pose again when swapped back.

Also in place: the canonical formatter, templates and `#include`, and coded diagnostics with hints.

- In the editor, a saved source rebuilds its Blueprint, and a change made to the Blueprint is written
  back into its source: values in place, structure by rewriting the block it is in. When both changed,
  the editor lists the conflict and merges on request. Node positions survive rebuilds. See
  [WriteBack.md](Docs/WriteBack.md).

Not yet:

- **The VS Code extension is built but not published.** It gives highlighting, an outline, navigation
  across includes, diagnostics and formatting through `dab.ps1`.

The plugin is beta (version 0.1.0).

## Requirements

- Unreal Engine 5.8.
- Windows and PowerShell for `Tools/dab.ps1`.
- The plugin is not enabled by default. Enable it in the project's `.uproject`. It enables
  `PropertyAccessEditor`, which the generated bindings use, and `ControlRig`, which the Control Rig front end
  builds on.

## Modules

| Module | Type | What it holds |
|---|---|---|
| `DreamAnim` | Runtime | Animation sets (`UDreamAnimSet`) and `UDreamAnimLibrary`, the run-time support generated Blueprints call. The only module a packaged game loads. |
| `DreamAnimLang` | UncookedOnly | Lexer, parser, canonical printer, `#include` and template expansion, the model. |
| `DreamAnimCompiler` | UncookedOnly | The checker, the generator, the decompiler, write-back, the driver the command line and the editor share, and the `-run=DreamAnim` commandlet. |
| `DreamAnimEditor` | Editor | Keeping Blueprints and their sources in step (rebuild on save, write-back, conflicts), the Content Browser and Tools menu entries, the Dream Anim message log, and the Dream Anim Set asset type with its slot editing. |
| `DreamAnimTests` | UncookedOnly | Automation tests, including the ALS-Refactored round trip. UncookedOnly so they also load under `-game`. |
| `DreamAnimRig` | Editor | The Control Rig front end: the checker for `.dcr` files, the generator that builds Control Rig assets, and the decompiler that reads them. It registers itself with the driver when the editor starts. |
| `DreamAnimRigTests` | Editor | Automation tests of the Control Rig front end, including rebuilding the engine's own Control Rigs from their text. |

## Quick start

Sources live in the project's `DAnim/` folder, or in `DAnim/` of an enabled plugin.

1. Write `DAnim/Characters/AB_Hero.dab`. The names below are from the UE5 third-person template; use
   your own skeleton and animation:

   ```dab
   AnimBlueprint(Name="Characters/AB_Hero", Root="Game")
   {
       Settings = {
           Parent   = AnimInstance;
           Skeleton = SK_Mannequin;
       }

       Graph = { Output = SequencePlayer(Sequence = MM_Idle); }
   }
   ```

2. Check it, then build it into `/Game/Characters/AB_Hero`:

   ```
   Tools/dab.ps1 check -Project D:/MyGame/MyGame.uproject
   Tools/dab.ps1 build -Project D:/MyGame/MyGame.uproject -File DAnim/Characters/AB_Hero.dab
   ```

   With the editor open you can skip the command line: saving the file rebuilds the Blueprint, and
   what you change in the Blueprint is written back into the file ([WriteBack.md](Docs/WriteBack.md)).

3. Turn an existing Blueprint into text, with **Write as DreamAnim Text** on it in the Content Browser or
   from the command line. The file lands in `DAnim/`, mirroring the package path:

   ```
   Tools/dab.ps1 decompile -Project D:/MyGame/MyGame.uproject -Asset /Game/Characters/ABP_Hero
   ```

   Read the comment at the top of the result: it lists anything the text cannot hold, such as event
   graph logic, which belongs in C++. See [Decompiling.md](Docs/Decompiling.md) before rebuilding a
   decompiled Blueprint in place.

## Command line

`Tools/dab.ps1 <command> [options]`. `make` builds C++; `build` compiles text into assets.

| Command | What it does |
|---|---|
| `make` | Builds the test host's editor target: the plugin's C++. |
| `test [-Preset P] [-Filter F] [-NoBuild]` | Runs `make`, then the automation tests headless in the test host. Presets: `Quick` (the default: language, checker corpus, driver, write-back, editor), `RoundTrip` (every ALS Blueprint decompiled, checked, generated and compared, also with an animation set), `Behavior` (the ALS character and generated Blueprints run, poses compared), `Rig` (the `.dcr` front end, the engine's Control Rigs read and written as text, and write-back), `RigRoundTrip` (those rigs rebuilt from their text and compared as text and as models), `RigBehavior` (rebuilt rigs, a modular biped among them, run side by side with the originals), `All`. `-Filter` replaces the preset's tests. |
| `build [-File F] [-Root R] [-NoSave] [-Json J]` | Compiles the `.dab` and `.dai` sources into Animation Blueprint assets, and the `.dcr` sources into Control Rig assets, and saves them. `-NoSave` keeps them in memory only. |
| `check [-File F] [-Root R] [-Json J]` | Parses and checks: includes, templates, names. Nothing is generated. |
| `fmt [-File F] [-Root R] [-Write \| -Verify] [-Json J]` | Prints the canonical text. `-Write` rewrites the files that differ, keeping their line ends. `-Verify` writes nothing and fails on any file that is not canonical. |
| `decompile (-Asset A[,B] \| -Under /Game/Folder) [-AnimSet S] [-Out O] [-Stdout] [-Force] [-Json J]` | Animation Blueprints and Control Rigs to text, under the project's `DAnim/` unless `-Out`. `-Stdout` prints instead. A file that exists and differs is replaced only with `-Force`. `-AnimSet` moves their animations into slots of that animation set. |
| `vocab (-Out O \| -Stdout) [-RigUnits]` | What the languages know, as JSON: the grammar version, the words of each kind of document, every anim node type with its pins; `-RigUnits` adds the Control Rig units. See [Tools.md](Docs/Tools.md). |
| `dal [-File F] [-Root R] [-Dal D] [-DalModule M]` | Compiles the `.dal` logic sources into C++ with the dal compiler; see [Logic in .dal](#logic-in-dal). |

- `build`, `check`, `fmt`, `decompile` and `vocab` run `UnrealEditor-Cmd <project> -run=DreamAnim`. The project
  is `-Project`, else the project above `-File`, else the plugin's test host. `make` and `test` use the
  test host unless `-Project` is given.
- Without `-File`, these commands cover every source under the source roots: the project's `DAnim/`
  and the `DAnim/` of every enabled plugin. `-Root` replaces those roots. `-File` is absolute, relative
  to the current folder, or relative to the project. A `.dat` given as `-File` stands for the documents
  that include it.
- `build` orders the sources: interfaces first, and every document after the DreamAnim assets it names.
- The engine follows the project's `EngineAssociation`, using registered engines or Epic Launcher's
  installation list. `-EngineRoot I:/UnrealEngine/UE_5.8` selects an explicit installation.
- `#include` resolves against the including file's folder first, then the source roots.
- Diagnostics print as `<file>(<line>,<col>): error DABnnnn: message`, with an indented `hint:` line when
  there is one. `-Json` writes them all as JSON. `-Out` and `-Json` are relative to the project.
- A build writes packages. Close any editor that has the project open; the script warns when one does.
- The engine log of each run is kept in `<project>/Saved/DreamAnim/`. `-Raw` shows the whole log.

| Exit code | `build`, `check`, `fmt`, `decompile` | `test` | `make` |
|---|---|---|---|
| 0 | no errors | green | built |
| 1 | errors (for `fmt -Verify`, a file not canonical) | red: a test failed or an ensure fired | |
| 2 | the run did not finish: a crash, a timeout, no summary | not judged: the build failed, the editor crashed or timed out, or too few tests ran | failed |

Test results land in `<host>/Saved/DreamAnimTests/<time>-<preset>/`: the engine's `index.json`, the run
log and `summary.md`.

`Tools/Tests/Test-DabTools.ps1` checks the CLI's engine selection, test exit codes, host refresh and the
`.dal` step (against a stand-in compiler) without running Unreal. Run it with PowerShell 7 and
`-NoProfile`. Refreshing a test host preserves its engine association;
`Tools/TestHost/New-DreamAnimTestHost.ps1 -EngineAssociation 5.8` explicitly changes it.

### Logic in .dal

A `.dal` file is logic written for the dal compiler (DreamAnimLogic), which generates the C++ anim instance
a `.dab` Blueprint derives from. The compiler is not part of the plugin: `-Dal <folder>`, or the
`DREAMANIM_DAL` environment variable, names the folder that holds its `dal` package. Without either, `.dal`
files are left alone. Python is `DREAMANIM_PYTHON`, else `python` on the PATH.

```
$env:DREAMANIM_DAL = 'I:\DCC\DreamAnimLogic'
Tools/dab.ps1 dal -Project MyGame.uproject
Tools/dab.ps1 build -Project MyGame.uproject
```

- The sources are the `.dal` files under the project's `DAnim/` and the `DAnim/` of the plugins inside
  the project, or under `-Root`, or the one `-File`.
- Each source's C++ goes to `Source/<Module>/Public/Dal/` of the project or plugin the source is in, with
  `<MODULE>_API` on its class. The module is `-DalModule`, else the descriptor's first `Runtime` module. The
  module needs the dependencies the generated header lists at its top (`Engine`, and `EnhancedInput` for
  input actions).
- A `.dab` uses the generated class by name: `Settings = { Parent = HeroGait; }`.
- `dal` compiles. `build` compiles first and stops on an error; when generated C++ changed it builds the
  project's editor target before the `.dab` sources, unless `-NoBuild`. `check` checks the `.dal` sources
  as well. With a `.dal` as `-File`, `build` and `check` stop after it.
- The compiler rewrites a file only when its content changes. Files of a source that was deleted stay
  until you remove them.
- Diagnostics print as `<file>(<line>,<col>): error DALnnnn: message`. `-Json` does not hold them.
- `dal` exits 0 when everything compiled, 1 on errors in a source, 2 when there is no compiler, a source
  has no module to go to, or the compiler stopped. `build` and `check` give 2 the same way, and `build`
  gives 2 when the C++ build fails.

## Documentation

| Page | Contents |
|---|---|
| [Language.md](Docs/Language.md) | Writing `.dab` files: every section, node, state machine rule and value. |
| [AnimSet.md](Docs/AnimSet.md) | Animation sets: slots, the set asset, swapping at run time. |
| [ControlRig.md](Docs/ControlRig.md) | Writing `.dcr` files: every section, statement, expression and value. |
| [Decompiling.md](Docs/Decompiling.md) | Turning existing Blueprints and Control Rigs into text, and migrating a character. |
| [WriteBack.md](Docs/WriteBack.md) | Working in the editor: rebuilds, write-back, conflicts, node positions, settings. |
| [Diagnostics.md](Docs/Diagnostics.md) | Every `DABnnnn` code and how to fix it. |
| [Grammar.md](Docs/Grammar.md) | The formal grammar, the canonical format and the grammar version. |
| [Changelog.md](Docs/Changelog.md) | What each grammar version changed in the text. |
| [Tools.md](Docs/Tools.md) | For tools that read or write the sources: the vocabulary JSON, checking from a running editor. |
| [Mapping.md](Docs/Mapping.md) | How the text maps onto the Blueprint model. |

## Layout

| Path | What |
|---|---|
| `Source/` | The seven modules. |
| `Docs/` | The pages above. |
| `Tests/Corpus/` | Parser, formatter and template cases, and the decompiled ALS-Refactored Blueprints the tests compare against. |
| `Tools/dab.ps1` | The command line. |
| `Tools/TestHost/` | Creates the host project the tests run in. |
| `Tools/Survey/` | Scripts that export Animation Blueprints to T3D and summarise them. |
