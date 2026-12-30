# Touch test for the Home TV

Step 1 of [the touch update](../../docs/messaging/PLAN.md), and the measurements that followed.
The one-hour photo check is gone, because the normal firmware now reads touch itself.

| PlatformIO environment | What it is | What it proves | What it doesn't |
| --- | --- | --- | --- |
| `cyd_st7789_touch_test` | Stand-alone test. No Wi-Fi or settings | The touch chip answers, presses land within 10 pixels, five brightness steps work, GPIO26 beeps if a speaker is fitted | Anything about photos |

It doesn't change the partition map and saves nothing on the TV. Never release it.

## Before flashing: full backup

Do this on the computer with PlatformIO, with only the Home TV plugged in. The backup holds
the TV's firmware, settings and saved photo, **including the Wi-Fi and TV passwords**. Keep
it in the private copy, never in this repo.

Hold the BOOT button on the back before starting each backup, restore or upload, and let go
once it says "Chip is ESP32". The Home TV doesn't enter download mode by itself.

Run these from `firmware/`. Replace `COM3` with the TV's port and `BACKUP` with a full path
in the private copy, ending in `home-tv-before-touch.bin`.

1. Save the whole 4 MB. If it fails, use `--baud 115200`.

   ```
   pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32 --port COM3 --baud 460800 --after no_reset read_flash 0 0x400000 "BACKUP"
   ```

2. Compare it with the TV. It must say `verify OK (digest matched)`.

   ```
   pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32 --port COM3 --baud 460800 verify_flash 0 "BACKUP"
   ```

Don't go on without that message. Never use **Erase Flash**.

## Touch, brightness and beep

Upload `cyd_st7789_touch_test`, then open the monitor at 115200 baud.

1. Leave the screen alone while it checks the chip. If it says the chip isn't answering or
   reads as pressed, take a photo and stop. The bottom line shows the live raw values, where
   z is pressure: stuck at 0 or 4095 means no working XPT2046 was found on these pins.
2. Hold a pen cap or stylus on each yellow cross until the next one appears.
3. Do the same on the five blue crosses. All five must be within 10 pixels.
4. Draw with the stylus, then a finger. Try Dimmer, Brighter, Beep and Clear. Redo repeats
   steps 2 and 3. Check that the lowest brightness is readable.

The BOOT button on the back changes brightness and beeps, even if touch doesn't work.
Don't hold it while plugging in the TV.

## Put the normal firmware back

This returns the TV exactly to how it was, including its settings and saved photo.

```
pio pkg exec -p tool-esptoolpy -- esptool.py --chip esp32 --port COM3 --baud 460800 write_flash 0 "BACKUP"
```

Then check that photos change and the website shows the Home TV checking in. If the backup
is lost, build `cyd_st7789` with the real settings and upload it.

## Results

Home TV, 2026-12-28, by finger instead of a stylus:

| Check | Result |
| --- | --- |
| Touch chip | Answers on the expected pins |
| Accuracy | Pass. Off by 2.6 (top left), 6.7 (top right), 4.7 (bottom right), 5.2 (bottom left) and 5.6 (center) pixels |
| Brightness, beep and buttons | Brian reports they all work. No speaker is fitted, so sound itself is untested |
| Drawing | Follows the finger, but looks dotted: the test draws one dot per reading. The real drawing screen must join the points into lines |
| Photos for an hour | Pass. 61 minutes without a restart, 220 photos, longest gap 58 seconds, 3 presses |
| Least memory left | **Under 1 KB** (shown as `0K`). See below |

The memory figure adds up the lowest point of each memory area, which may not have happened
at the same moment, so the real low may be higher.

The normal firmware was then watched for 19 minutes on the same TV, after its backup was
restored. Every photo download and check-in shown succeeded, and memory didn't shrink over time:

| Moment | Free memory |
| --- | --- |
| Between connections | About 75 KB |
| Secure connection open | Mostly 19 to 26 KB; largest single piece 6.9 KB |

So each secure connection takes about 50 KB, and one is open or opening most of the time.
These are readings at single moments and none came near 1 KB, so the dip in the one-hour
test is still unexplained. It may be a brief peak while a connection is being set up, but
that's a guess. The normal firmware doesn't report its lowest point. Before adding the new
screens, make it report that, then measure it again.

### Memory run, 2026-12-28

The one-hour build with the [memory report](../README.md#memory-report), on the Home TV for
66 minutes without a restart:

- **The dips are real.** The lowest real total was 248 bytes, 907 ms into a photo connection.
  It fell below 1 KB in 36 of the 66 minutes, and below 4 KB in 65, so it isn't only a startup problem.
- They came during photo connections, check-ins and update checks, plus once at 8 seconds
  before any secure connection, when about 72 KB was free just afterward.
- **They may be causing failures.** For about 50 seconds, 13 connections in a row failed with
  SSL error -32512 (out of memory). About 67 KB was free, but the largest piece was only
  32 KB, so the memory was broken into pieces. It was 57 KB just after startup. It recovered by itself. Longest photo gap: 69 seconds.
- Photos otherwise loaded normally: 206 shown.

**Cause: bursts of incoming Wi-Fi data.** A 12-minute run of `cyd_st7789_memory_trace`, which
prints the latest memory requests when memory runs low or a request fails, caught 33 cases. Each
was set off by the Wi-Fi software asking for a buffer for incoming data; in 32 the request failed.

- At startup it took 28 buffers of 2,308 bytes in 4 ms, about 65 KB, leaving 728 bytes.
- The Arduino Wi-Fi setup allows 32 of these buffers, about 74 KB. That is about all the TV has
  free, and far more than the 15 to 26 KB left while a secure connection is open.
- Lowering that limit was the likely fix. The next run tested it.
- Not known: what the incoming data is. It arrived about every 0.3 seconds, which suggests
  messages the router sends to every device. The 13 failed connections didn't happen again in
  this run, so the link to the bursts is likely but not proven.

### Lower Wi-Fi limits, 2026-12-30

`cyd_st7789_wifi_limit` allows fewer receive buffers than the usual 32. Six (about 14 KB) is the
lowest number ESP-IDF 4.4 supports with this Wi-Fi setup; ten is about 23 KB. The TV's log
confirmed each limit was in use. One 20-minute run of each on the Home TV, against the first
20 minutes and all of the 66-minute run:

| | Limit 6, 20 min | Limit 10, 20 min | Limit 32, first 20 min | Limit 32, 66 min |
| --- | --- | --- | --- | --- |
| Lowest total memory | 1,784 bytes | 492 bytes | 348 bytes | 248 bytes |
| Minutes below 1 KB | 0 of 20 | 14 of 20 | 9 of 20 | 36 of 66 |
| Minutes below 4 KB | 19 of 20 | 20 of 20 | 19 of 20 | 65 of 66 |
| Photos shown | 57 (2.9 a minute) | 65 (3.3) | 59 (3.0) | 206 (3.1) |
| Longest photo gap | 47 s | 31 s | 69 s | 69 s |
| Failed connections | 0 | 0 | 13 | 13 |
| **Photos that broke off partway** | **5 of 63** | 0 of 66 | 0 of 61 | 0 of 209 |
| Restarts | 0 | 0 | 0 | 0 |

**The limit alone can't fix this.** Six helps memory but breaks downloads. The TV keeps the old
picture and tries again, so a viewer only sees a longer wait. Ten downloads well but memory runs
as low as before. Normal builds therefore keep the limit of 32.

- Memory is tight even at 6. The sum of area lows reached 308 bytes in both runs, so there may be
  dips too short for the once-a-millisecond reading.
- The likely reason for the broken downloads is that bursts fill the 6 buffers and photo data
  is dropped. That is a guess; the log only shows that the data stopped or the connection closed.
- Having no failed connections proves little. Those 13 came in one 50-second spell in 66 minutes.

### What the bursts are, and the fix, 2026-12-30

A 20-minute run that counted incoming data on the Home TV found that nearly everything delivered in
the largest bursts was meant for every device or a group: mostly device discovery (mDNS, SSDP),
address lookups (ARP) and IPv6. Each takes a full 2,308-byte buffer, however small it is.
[`wifi_filter.cpp`](../src/wifi_filter.cpp) now drops these as they arrive. The same run with it:

| 20 minutes, Home TV | Before | With the filter |
| --- | --- | --- |
| Lowest total memory | 380 bytes | 7,888 bytes |
| Minutes below 4 KB | 20 of 20 | 0 of 20 |
| Wi-Fi buffers refused | 1,134 of 9,489 | 1 of 8,267 |
| Photos shown | 68 | 66 |
| Photos that broke off, failed connections, restarts | 0 | 0 |

It just misses the review's targets of 8 KB and no refusals. After this run the filter also began
dropping group messages that a router sends to each device by name.

The refused buffers were never looked at, so what was in them is a guess. The filter hasn't been
tried on the Away TV's network.

### The screens, 2026-12-30

The Home TV with scripted presses sent over USB (`tools/ui_driver.py`), talking to a throwaway
copy of the website (`tools/ui_portal.py`) with sample pictures. All passed:

| Check | Result |
| --- | --- |
| Every screen, reading, replying, drawing, replay, clock, photo swipes | Work, checked in screenshots |
| Sending with a lost connection, a busy website, or a restart right after Send | Each arrived exactly once |
| Unfinished drawing after a restart | Still there |
| Offline, one-photo and empty albums | The saved or only photo comes back |
| A press stuck for a minute | Ignored; the next tap works |
| The largest drawing allowed, widest pen | Repaints in 12 seconds without a restart |
| Altered update | Rejected |
| Good update | Installed and confirmed |
| Update that never shows a photo | Undone after 181 seconds and not tried again |

The updates used a throwaway key, the test website and the new firmware as the updater. They don't
prove an update from 1.0.2, with the real key, or from the live website.

The normal build then ran for an hour on the live website:

| 60 minutes, Home TV | Result |
| --- | --- |
| Lowest total memory | 9,004 bytes, and never below 8 KB in any minute |
| Photos shown, broken off | 178, 0 |
| Longest photo gap | 40 seconds |
| Check-ins, update checks | 91 and 6, all answered |
| Restarts | 0 |
| **Failed connections** | **1**, out of memory (SSL error -32512). The next photo came 13 seconds later |

The failed connection began a second after another closed. About 69 KB was free, but no piece was
larger than 32 KB. The likely cause is leftovers of the previous connection, which is partly a guess.

No touches appeared for 59 minutes. Then someone appears to have done the setup crosses, which
agreed within 2.9 pixels, and opened a few screens. That isn't a measure of accuracy elsewhere.

Fixes that followed, tested on the Home TV with the test website:

| Problem | Fix | Test |
| --- | --- | --- |
| Endless false touches could block updates | After a day without a check, it goes ahead and closes the menus | Passed with the day cut to 3 minutes: nonstop taps, an open drawing, and a reply or drawing sent during the download. Nothing was lost or sent twice |
| Wi-Fi dropping during an update restarted the TV. 1.0.2 has this fault too | The updater checks that the connection still exists | Cut at several moments: the TV stays up and can update later |
| A connection could start before the last one's memory was free | It waits up to 3 seconds for room | A forced one-second shortage: waited, then connected. A five-second one: that connection failed, the next worked |
| A release could be built with the wrong update key, so the TV would refuse all later updates | `release.py` refuses to sign it | Unit test |

With these fixes the normal build ran on the live website for 21 minutes: 66 photos, none broken
off, no failed connections or restarts, lowest memory 8,908 bytes. It waited for memory 10 times,
for 0.15 to 0.75 seconds, and each connection then worked.

Not tested: a planned check with real fingers, the setup crosses, how drawing feels, sound, colors
on the panel, the live website's new routes, and the Away TV or its network.

## Notes

- The touch pins come from the [community pin list](https://github.com/witnessmenow/ESP32-Cheap-Yellow-Display/blob/main/PINS.md):
  clock 25, data in 32, select 33, data out 39.
- `XPT2046_Bitbang_Slim` is GPL-3.0. That adds duties if built firmware is ever shared,
  which this project already forbids because it contains passwords.
- The library's own scaling sends a press past the left or top edge to the opposite side, so
  only its raw values are used.
