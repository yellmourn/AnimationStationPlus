# AnimationStationPlus: notes for Claude

- Jason does not write code. Claude writes everything; Jason tests installers from GitHub Releases. Explain in plain language.
  Say clearly what hasn't been tested on a real PC. The About window says "Created by Jason P" and "Coding by Claude AI by Anthropic";
  no last name anywhere in the program or on public pages. American spelling.
- Look: strongly inspired by Toon Boom Harmony (Jason's wish), but only our own names, icons and artwork.
- All code goes here. PhotoEditorPlus is only a source to copy from: never change it.
- C++17 + Qt 6 Widgets, Windows 10 1809+. CI: Qt 6.8.3 MSVC; must also compile with Qt 6.4 (local checks on Linux).
- `core/` (static lib aspcore, no widgets; the later companion app will use it): `Model` (plain values, copying is cheap, undo = copies),
  `Render` (always from original pixels), `Bend` (grid, pins, bones, `reach` = a limb follows its hand), `Paint` (strokes, fill, cut),
  `Psd` (reads layered files), `ProjectFile` (folder + one zip per scene, `kFormat`), `Zip`, `Gif`, `Video` (FFmpeg as its own
  process), `Recovery` (unsaved work), `SafeFile` (never write over a person's file directly).
- `src/`: `Document` (apply/preview, undo, frame, selection, chosen frames), `Canvas` (posing; drawing and cutting in `CanvasDraw.cpp`, bending
  and pulling in `CanvasRig.cpp`), `Panels` (Color, Drawings), `Timeline` (also the list of parts), `MainWindow` (all commands in
  `makeActions`, ids in `m_actions`), `Dialogs`, `Splash`, `Theme` (colors, icons as SVG paths).
- A frame without a pose uses the last pose before it. A part's position is where its turning point is, in the drawing space of its parent.
  `Drawing::at` = where the picture lies in the space of its part, so a drawing can grow without anything moving. `Part::anchor` = the spot of the
  parent a part hangs on (it goes along when the parent bends).
- `Scene::stand(frame)` = how everything stands in a frame: the way between poses (`Pose::move`), loops and pins are worked out there and nowhere
  else. `Part::pose(f)` returns a value; change poses through `poseForEdit`, and through `Part::changeRange` when frames are chosen.
- A reference into `scene.parts` goes stale when the scene was copied in between (lists are shared until changed).
- The pages of the tool options stand in the order of `Canvas::Tool`.
- Heads that turn, in two ways:
  Drawings: `Control::blend` = the views of a board turn into each other (`Morph` = matches two outlines and bends both pictures, in 2D only). In a pose:
  `blendFrom`/`blendTo`/`blend`; in `Change`: `gone` (the far ear), `whole` (one picture of the whole head), `atOnce`. Two pictures are never seen through each
  other: halfway it swaps. Don't work out places in 3D from drawn views: that is patented (US 8,791,942). `Turnaround` = makes the views from files
  (layered ones part by part, plain ones as `whole`), mirrors them and puts them on the board; `src/TurnDialog`. `StarterViews` = side views of our character.
  3D models: `Solid` (never changes once made; own reader for .glb/.gltf/.vrm, `third_party/ufbx` for .fbx/.obj; `SolidPractice` = our own head) and `Toon` (draws it on the
  processor: `sheet` = color, line, direction apart, `finish` puts them together, `draw` keeps the last pictures). `Part::solid` takes the place of the drawings,
  `Part::cartoon` = how it is drawn, `Pose::dials` = turn, tip, roll, joints, expressions (names at the top of Solid.h). `src/ModelPanel` = the "3D" panel. Kept as `models/<id>.zip`.
  In code that runs in several threads, read shared lists only as const (a hidden copy there crashed now and then).
  Checks: `ASP_ONLY=turning`; `ASP_MODELS=<folder>` tries real models (never commit them), `ASP_HEADS=<dir>` writes our heads as layers for `tools/practice_files.py --heads`.
- Format 5 (3D models, blended views); 1 to 4 are still read. Sounds lie as files in the project's "sounds" folder, recovery shares them.
- Sound: `Sound` (16-bit stereo 48 kHz; `Mixing` = what is heard, also for the video), `SoundDevice.cpp` (`SoundOut`, `SoundIn` = winmm; silent elsewhere). While
  playing, the picture follows `SoundOut::heard()`. `Lips` = mouth shapes: Rhubarb (own process, `lips/` next to the program, CI fetches it by checksum
  `RHUBARB_SHA256` and adds `installer/utf8.manifest`, or it fails in folders with letters outside English) or our own simple listener when it isn't there or fails. `Part::mouth` = which drawing is which shape, `Part::voice` = the clips it speaks.
- Character: boards (`Control`: looks at places, keys in time; a turn or a face) and helpers (walk, blink, breathe, swing) are added up in `Scene::stand` on top of the
  hand-made poses. `Stand::byHand` = without them: canvas drags and the Pose panel work on that, so helpers never end up in a pose. Same result every time (no
  random numbers without a seed). Roles (`CharacterMake.cpp`) = which part is a leg, an eye...; guessed from names. `Movement` = ready and own movements, become
  poses. `Starter` = our own practice character and mouths.
- Timeline rows: value >= kSound = a sound, >= kBoard = a board, else a part. Sounds stand on top.
- `CharacterPanel` and `SoundPanel` set their own height (`event()`): the scroll area is late when rows appear. New buttons there need short texts (width check).
- Don't use QKeySequence::Undo (on Windows it holds Alt+Backspace too). Never name a member slots or signals.
- The window must fit a 1366 x 768 screen (checked): panels go through `scrolled()`.
- Saved panel arrangements: raise `kLayoutVersion` in MainWindow.cpp when panels change.
- Checks: `cmake -S . -B build -G Ninja && cmake --build build && QT_QPA_PLATFORM=offscreen build/aspcheck [folder for pictures]`. A new command or
  feature gets a check there. `ASP_AUTOSAVE_SECONDS` = shorter autosave. One part alone: `ASP_ONLY=studio` (names in `main`), timings: `ASP_ONLY=speed`, a small screen: `ASP_SMALL=0.4`.
  `ASP_ONLY=cartoon` = the new windows plus a small cartoon as MP4; `ASP_VOICE=<wav>` = a real sentence for it and for the listener check.
- Lessons (Help > Lessons, F1; Jason's wish): **every feature comes with at least one lesson**, in the same pull request. They teach, and Jason tests new
  versions with them. To add one, no existing file has to change:
  1. `resources/lessons/<NN>-<topic>.json` = one heading of the list, in the order of the numbers (10 first steps, 20 posing, 30 drawing, 40 figures,
     50 characters, 52 heads that turn, 60 sound): `{"group", "lessons": [{"id", "title", "minutes", "about", "scene", "files", "steps": [[text, spot, done], ...]}]}`.
     Signs for texts, spots and done: top of `src/LessonCoach.h`. One thing to do in each step, short everyday words. What leaves no undo step
     can call `MainWindow::happened("event:<name>")`.
  2. Something to practice on: `static LessonScene x("name", [](Asp::Project& p) { ... });` in any file of src (ours: `PracticeScenes.cpp`), built from
     our own art: `Lessons::picture("art/robot.svg", "Head")` = one group of a drawing in resources/lessons/art. Files a person opens in a lesson
     (pictures, sounds) lie in `resources/lessons/files/<set>/`, named in "files"; an .svg becomes a .png there. Only our own artwork.
     `tools/practice_files.py` made the .psd and the sounds.
  3. `static LessonPlay x("id", {{1, [](LessonTest& t) { ... }}, ...});` in a file of its own in tests (`LessonPlay.h`): plays every step that has
     a sign for done. The checks fail without it, and when a text names something that doesn't exist.
  Pins count from the frame they are set in, and only for later frames: such a step needs a "go to frame" in between.
  Two runs of aspcheck at once need a HOME each (they share their settings). Also look at it with `ASP_SMALL=0.4`.
  Check: `ASP_ONLY=lessons [ASP_LESSON=<id>] build/aspcheck <folder>` (a picture of every step in `<folder>/lessons`).
- Every push to main publishes a release: one pull request for what belongs in one release, and rewrite `installer/whats-new.md` for it.
- Something new by others needs an entry in resources/licenses/others.html.
- Installer: `installer/AnimationStationPlus.iss`; raise `AgreementVersion` when the agreement's meaning changes. Silent installs need `/IAGREE`.
