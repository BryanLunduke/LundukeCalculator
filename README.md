# Lunduke Calculator

The desktop calculator for LCOS. It is a GTK 3 application with a paper
tape, exact rational arithmetic, and three faceplates that share that tape.

Version 1.1.0. License: GPL-3.0-or-later.

## What it does

* Every calculation is printed on a scrolling paper tape. Click a line to
  edit it and everything below recalculates. Drag a number left or right to
  scrub it. Click a result to copy it. The tape is saved under
  `~/.local/share/lunduke-calculator/` and comes back next time.
* Arithmetic stays exact when it can. `0.1 + 0.2` is `0.3`, and
  `1/3 + 1/6` is `1/2`. Powers such as `2^1000` are full integers. Pi and
  other irrationals use MPFR at the precision chosen in Preferences.
* Natural input covers units, dates, times, and percentages, all offline:
  `5 ft 11 in in cm`, `350 mi / 11 gal in mpg`, `100 km/h in mph`,
  `2 GiB in MB`, `32 F in C`, `Dec 25 - today`, `3h 40m + 2h 35m`,
  `15% of 84.20`, `84.20 + 15%`, `15% + 84.20`.
* Name a line with `rent = 1450` and use `rent` later. `ans` or `_` is the
  previous result.
* Basic, Scientific, and Programmer faceplates share the tape. Programmer
  mode shows hex, decimal, octal, and binary together, with clickable bits
  at 8, 16, 32, or 64 bits.
* The display draws fractions, roots, and superscripts as you type, with a
  live result before Enter.
* File, Edit, View, Mode, and Help are a classic menu bar. The window
  follows the GTK theme. There is no header bar and no network access.

`m` means meters on its own, and minutes when it is added to hours, as in
`3h 40m`. Inches are `in`, and the conversion word is also `in`, so
`5 ft 11 in in cm` is the height in centimetres. `to` works as well:
`5 in to cm`. Currency conversion is intentionally absent.

A month and day without a year means that date in the current year.
`today` is the local civil date.

A percent next to a plain number adjusts that number. `84.20 + 15%` and
`15% + 84.20` are both 96.83, and `84.20 - 15%` is 71.57. `200% - 50%`
stays a percent, 150%. `15% of 84.20` is fifteen percent of that amount.

`1/2 s` is half a second. `1/(2 s)` is half a reciprocal second, and
`(1/2) s` is the same half second written out.

Adding or subtracting months in one expression keeps the original day, so
`Jan 31 + 1 month - 1 month` is Jan 31 again. A single step that lands
past the end of a shorter month still clamps: `Jan 31 + 1 month` is
Feb 28 (or Feb 29 in a leap year). The next line sees that clamped day.

Two absolute temperatures are not added. Subtract them to get an interval,
or add a plain number or an interval to a temperature.

Huge inputs are refused instead of freezing the window. Factorials stop at
10,000, and exponents whose results would exceed about two million bits are
declined with a plain error.

## Build

```sh
meson setup build
ninja -C build
xvfb-run meson test -C build
```

The binary is `build/lunduke-calculator`. Settings go in
`~/.config/lunduke-calculator/settings.ini`.

## Package

```sh
./packaging/build-deb.sh
```

That produces `lunduke-calculator_1.1.0-3_amd64.deb`.

## Later, not in this version

The engine evaluates a parsed expression against a variable environment, so
a later graphing window can sample `sin(x)*x`, a financial faceplate can
reuse the same numbers, and an RPN mode can call the same operations on a
visible stack.
