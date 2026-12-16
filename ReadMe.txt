BallFarm -- config driven automation
====================================

SFML 3.1.0 (or compatible) is required to run.

Building
--------
    make compile
    make run

Running
-------
    ./app                       uses config.txt in the current directory
    ./app myconfig.txt          uses a different config file

The simulation is fully data driven. Every setting that used to be hardcoded
in globals.h / main.cpp is now read from a plain text config file. One run can
contain any number of rounds; after each round's winner banner is shown the
program automatically advances to the next round and records a separate clip
(output_1.mp4, output_2.mp4, ... or the `output=` value you specify).

Config file
-----------
Format: key=value, with '#' or '//' for comments. Blank lines are ignored.

    [round Some Name]     start a new round
    key=value             set a value on the current round

Rounds inherit the values of the round before them, so you only have to write
the keys you want to change. See config.txt for a fully commented example
listing every available key, including:

  * Physics / globals: fps, screen dimensions, polygon sides, rotation
    speeds, delta_t, restitution (e_global), speed cap, gravity, friction,
    ball to ball collision, scrolling, health bars, all hero ability timing.
  * Balls: `types=superman,batman` + `balls=3` to auto-generate balls, or
    explicit `ball=type:dim:vx:vy:x:y:health:restitution:vmax:rot` lines for
    per-ball control (type, size, starting velocity/position, health, etc.).
  * Win conditions: all_die, any_one_dies, one_certain_dies (with
    win_target=hero), only_one_lives.
  * Music: `music=Data/Audio/songN.ogg`, `music_volume=`.
  * Winner banner duration and per-round output filename.

Win conditions
--------------
  all_die           round ends when every ball is dead (draw)
  any_one_dies      round ends on the first death
  one_certain_dies  round ends when the hero named by win_target dies
  only_one_lives    round ends when exactly one ball is alive

The winner is printed to the console and shown as a banner before the next
round starts automatically.

Recording
---------
The offline recorder built into recorder.h writes one video per round and
mixes that round's audio. Nothing needs to be started manually.
