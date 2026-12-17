BallFarm  -  hero ball round maker (GUI edition)
=================================================

BUILD
  Needs SFML 3 (static, like before) and a C++17 compiler.
      make                       (SFML in ~/.local)
      make SFML_DIR=/path/sfml   (SFML somewhere else)
  Dear ImGui + ImGui-SFML are included in vendor/, nothing else to install.
  If linking says a library is missing, pass it:  make EXTRA_LIBS=-lharfbuzz
  (SFML 3.1 needs harfbuzz; 3.0.x does not).

RUN  (from the folder that contains Data/, bin/ and config.txt)
      ./ballfarm                 opens the GUI
      ./ballfarm other.txt       use another config file
      ./ballfarm --run           no clicking: record your last-used settings and quit
      ./ballfarm --data DIR      use another Data folder
  ffmpeg is taken from ./bin/ffmpeg, otherwise from your PATH.

USING THE GUI
  Left side = settings of ONE round, right side = preview.
  Tabs: Round (win rule, winner screen) | Heroes (pick heroes + count, per-hero
  overrides) | Arena (screen, polygon, physics) | Powers | Audio | Video | Info.
  "Record round"  runs ONE round and saves ONE mp4.
  "Preview only"  runs it on screen without saving.
  "Preview winner screen" shows the winner banner with the first hero.
  Presets = the [round ...] blocks of config.txt. "Save preset" writes them.

REMEMBERED SETTINGS AND VIDEOS
  When you close the program (or start a round) your current settings are written
  to last_session.txt and come back next time. Presets in config.txt are separate.
  Videos go to the Videos folder next to the program and are numbered
  automatically: 1.mp4, 2.mp4, 3.mp4 ... (change the folder or give a fixed file
  name in the Video tab).

CONFIG FILE
  Same format as before (old files still load). Every value is also in the GUI.
  New keys: winner_title, record, output, video_crf, video_preset, seed,
  random_start_speed, max_round_seconds, polygon_color/thickness, laser_width,
  batarang_size, web_size, damage_laser/batarang/web/hulk.
  Ball line:  ball=type:diameter:vx:vy:x:y:health:restitution:vmax:rot  (-1 = auto)

FILES
  main.cpp   window, GUI panels, record flow
  sim.h      arena, balls, hero powers, win logic, HUD, winner screen
  config.h   settings + reading/writing config files
  heroes.h   the hero table (add a new hero row here)
  assets.h   loads pictures/sounds once
  audio.h    logs sounds and mixes them into a WAV
  recorder.h ffmpeg pipe + final mux
  ui.h       small GUI widgets and theme
