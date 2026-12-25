# Reporting a problem

Everything the mod writes is in **`UNI2-IM\Logs\`**, beside the game. Send the files from the run where the
problem happened, not a later one.

| File | What it is |
|---|---|
| `UNI2_IM_<date>_<time>.log` | everything the mod logs, one file per run, kept for 3 days |
| `crash_<date>_<time>_<kind>.dmp` | a crash or hang dump, the ten newest kept |
| `UNI2_IM_meter_<date>_<time>_NN.csv` | frame meter traces, only with `[Debug] MeterTrace = 1` |

The log is always on: there is nothing to turn on. It holds the mod, the network and the GekkoNet lines in one
file, up to 20 MB. When the game starts, the mod deletes the logs older than 3 days, so copy the file before
that if you want to keep it.

## A match felt worse with the mod

Play the match that feels wrong, then send the `UNI2_IM_*.log` of that run. The network lines start with `Net:`.

There is one line per second of the match with the frame times, how long the mod
itself took each frame, the rollbacks, the ping and how many of your inputs the other side has not confirmed.
It also records every packet the mod sent, and the reason whenever it held one back.

That file is what separates the three possible answers: the mod costing you frames, the connection itself, or
the other player's machine.

## The game crashed

Send the `crash_*.dmp` from that run, with the session log. The log's last lines name the faulting module.

If there is no dump at all, the crash was one Windows handles on its own. Open **Event Viewer**, go to
**Windows Logs → Application**, find the **Application Error** entry for `uni2.exe`, and send the faulting
module name and offset from it.

## The game did not start, or hung with only a taskbar icon

Send the session log. Its last line says how far the mod got. Also say which other programs hook the game:
Special K, ReShade, RivaTuner or MSI Afterburner, Discord, OBS, the Steam overlay. The log lists every
non-Windows DLL in the process near the start and again at the first frame, but naming them helps.

## The frame meter or the hitbox viewer drew something wrong

Set `[Debug] MeterTrace = 1`, reproduce it, then send the `UNI2_IM_meter_*.csv` files with a screenshot. Each
row is one frame per player, with the pattern, the flags and what the meter drew, which is what settles a
disagreement with the game's own numbers.

For the hitbox viewer say your resolution and whether the game is fullscreen or windowed.
