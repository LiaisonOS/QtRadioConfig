# QtRadioConfig

The Radio Config application of **LiaisonOS 3.0**: a native C++/Qt 6 program to add,
edit, enable and test the radios of a station.

Author: Sylvain Deguire (VA2OPS)

Part of the [LiaisonOS](https://github.com/LiaisonOS) project.

## What it does

- **Add a radio** from the factory models (Brand, then Model).
- **My radios**: every saved radio with its live state. A USB radio shows
  *Connected* when its interface is plugged in; a Bluetooth radio shows *Paired*.
  The list follows plug and unplug events as they happen.
- **Edit a radio**: USB interface, sound card, KISS, CAT settings, audio levels,
  VARA FM (radios with VHF/UHF), Bluetooth TNC, notes.
- **Tests, inside the application**: Test CAT, Test PTT (with a STOP button and an
  automatic release), a diagnostic report, model search, COM port detection.
- **Safety rules**: one interface belongs to one radio; a radio with no device
  cannot be enabled; removing the interface of a radio changes that radio only.

## Build

Qt 6 (core, gui, widgets, network), qmake6, a C++17 compiler.

```bash
bash build.sh
```

## Use

```
QtRadioConfig [--touch on|off] [--radios-dir DIR] [--user-radios-dir DIR]
```

On LiaisonOS it is started from the menu or the taskbar.

## Licence

GNU General Public License v3.0 — see [LICENSE](LICENSE).
