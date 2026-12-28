# Lunduke Calculator

The desktop calculator for LCOS. It is a GTK 3 application with a paper
tape, exact rational arithmetic, and four calculator modes that share
that tape. The window wears one of three hardware faceplates.

Version 1.1.0. License: GPL-3.0-or-later.

## What it does

* Every calculation is kept on a paper tape. View > Paper Tape (Ctrl+T)
  shows or hides it; a fresh launch leaves it hidden until you turn it on,
  and that choice is remembered. Click a line to
  edit it and that line plus anything that depends on it recalculates.
  Drag a number left or right to scrub it; dependent lines follow.
  Click a result to copy it. Open tapes are saved under
  `~/.local/share/lunduke-calculator/` (`tape.txt` plus `tape-2.tape`,
  `tape-3.tape`, and so on) and come back next time, including the tape
  that was active. File > New Tape opens another tape, and File > Tapes
  switches among the ones that are open. Closing an extra tape removes
  its session file so it does not return. Save As writes a plain-text
  `.tape` file (type `text/x-lunduke-tape`) that you can read without
  the program.
* Arithmetic stays exact when it can. `0.1 + 0.2` is `0.3`, and
  `1/3 + 1/6` is `1/2`. Powers such as `2^1000` are full integers. Pi and
  other irrationals use MPFR at the precision chosen in Preferences.
* Natural input covers units, dates, times, percentages, and a few
  everyday phrases, all offline:
  `5 ft 11 in in cm`, `350 mi / 11 gal in mpg`, `30 mpg in L/100km`,
  `100 km/h in mph`, `8 Mbps in MB/s`, `1 cup flour in g`,
  `1 in in px`, `32 F in C`, `Dec 25 - today`, `3h 40m + 2h 35m`,
  `15% of 84.20`, `84.20 + 15%`, `15% + 84.20`, `20% off 80`,
  `15 is what % of 60`, `what % of 60 is 15`, `20% of what is 15`,
  `tip 18% on 64.20`, `tip 18% on 64.20 split 3`, `64.20 split 3`,
  `increase 50 by 10%`, `decrease 50 by 10%`, `% change from 50 to 60`.
  Pasting `$1,234.56` or `1.234,56 EUR` keeps the number and drops the
  currency mark. A pasted column can become one line each, or their sum.
* Name a line with `rent = 1450` and use `rent` later. `ans` or `_` is the
  previous result.
* Choose Basic, Scientific, Programmer, RPN, or Programmer RPN from the Mode
  menu (Ctrl+1, Ctrl+2, Ctrl+3, Ctrl+4, Ctrl+5). RPN is a four-line stack with
  HP ENTER, LASTx, and optional unlimited stack plus FIX/SCI/ENG display.
  Programmer RPN is an HP-16C-style integer stack with HEX/DEC/OCT/BIN,
  BYTE/WORD/DWORD/QWORD, signed and unsigned words, and the same Unlimited
  Stack toggle. In Basic and Scientific that menu is only the calculator modes.
  View sets Show Fractions, Degrees, Paper Tape, and Faceplate. A fresh
  install opens in Basic with the Classic Dark faceplate, and the last
  mode and faceplate are remembered. Programmer mode is a calculator: grouped
  hex, decimal, octal, and binary readouts (click a row, or the Mode menu,
  to set the input base), BYTE/WORD/DWORD/QWORD, and an optional bit grid.
  The tape, `ans`, and named values stay exact. The word size only changes
  the view, so 300 entered as a byte shows 44 and shows 300 again as a
  qword or back in Basic. `ans` is that exact value; the masked view follows
  the word size selected now. Float Inspector, Character Table, and Bitfield
  Editor are on the Tools menu in Programmer mode.
* `shl` and `shr` outside Programmer are exact integers (`1 shl 64` is
  2^64). `not` needs a word size, so it asks you to switch to Programmer.
  In Programmer those three operations wrap inside the current word.
* The display is a dot-matrix LCD. It shows the line you are typing and
  the current result, right-aligned to the last lit pixel. History stays
  on the paper tape. View > Faceplate chooses Classic Dark, Braun Light,
  or Backlit Amber. Classic Dark is the default.
* Lines that start with `#` are headings. `//` starts a comment, either
  on its own line or after an expression. `sum above`, `total`, and
  `average above` use the successful values since the last heading or
  blank line, and they do not include themselves.
* A wrong name is underlined. If something close exists, the tape offers
  it; click the offer or press Tab while editing the line.
* Results line up on the decimal point. Negatives are carbon red, units
  are a quieter color taken from the theme, and the input is tinted by
  numbers, names, and units. Digit grouping is a Preferences switch.
  `px` is an inch divided by the dpi in Preferences (96 by default), and
  `em` is that many pixels (16 by default).
* Long jobs such as `10000!` run on a background thread. The window stays
  responsive, shows a working indicator, and Esc or Stop abandons the job
  between steps, including between the calls of a nested trig expression.
  An angle whose reduction would need more than 262144 bits of precision
  is refused. A chain deeper than 256 operations, such as hundreds of
  trailing percent signs, is refused instead of growing the stack.
* File, Edit, View, Mode, Tools, and Help are a classic menu bar. Help >
  Keyboard Shortcuts lists the accelerators. The window follows the GTK
  theme. There is no header bar and no network access.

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

That produces `lunduke-calculator_1.1.0-6_amd64.deb`.

## Phrases and totals

| You type | Result |
| --- | --- |
| `20% off 80` | 64 |
| `80 + 20%` | 96 |
| `15 is what % of 60` | 25% |
| `what % of 60 is 15` | 25% |
| `20% of what is 15` | 75 |
| `tip 18% on 64.20` | the tip, 11.556 |
| `tip 18% on 64.20 split 3` | the bill plus tip, divided by 3 |
| `64.20 split 3` | 21.4 |
| `increase 50 by 10%` | 55 |
| `decrease 50 by 10%` | 45 |
| `% change from 50 to 60` | 20% |

`sum above` and `total` add every successful value since the last heading
or the last blank line. `average above` divides that sum by how many
values there were. A second total in the same section does not include
the first total. A blank line or a new heading starts a fresh section.
`ans` still means the previous result, and a heading does not clear it.

Cooking densities are grams in one US cup: flour 120, sugar 200, brown
sugar 220, butter 227, water the exact cup in millilitres, milk 245,
rice 185, salt 292, honey 340, oil 218, cocoa 86. `cup flour in g` is
120 g. `pt` is a printer's point (1/72 inch), not a pint; a pint is
`pint`. `mpg` is US miles per gallon. `ukmpg` uses the imperial gallon.
`L/100km` converts as the reciprocal of that distance per volume.
`bps`, `kbps`, `Mbps`, and `Gbps` are bits per second. `B/s` and
`KiB/s` are bytes per second, written as a compound unit.

On a 10,000-line tape of independent numbers, editing line 1 evaluates
only that line. The engine test prints `recalc_10k_ms`.

## Later, not in this version

The engine evaluates a parsed expression against a variable environment, so
a later graphing window can sample `sin(x)*x`, a financial faceplate can
reuse the same numbers, and an RPN mode can call the same operations on a
visible stack.
