# Stock UI battery percentage

This page describes the battery-only UI patch. It does not use Patchman's
topbar, external QML files, or any other Patchman feature.

## What changes

- `BatteryRemainingImageIcon.qml` keeps Sony's native battery image unchanged
  and places plain white percentage text (`NN%`, including the percent sign)
  to its left, with no box or border. It reads
  `/sys/class/power_supply/battery/capacity` with `XMLHttpRequest`; the
  percentage refreshes every 10 seconds. No custom battery fill or charging
  graphic is drawn.
- `StatusBar.qml` routes Sony's native battery images
  (`stat_sys_battery_full.png`, `level_1..4`, `empty`) through that component.
  Other status icons and all other UI remain unchanged.
- The player launch script must export `QML_XHR_ALLOW_FILE_READ=1`.

The value is Sony's reported capacity. It is not computed from voltage and is
not smoothed.

## Build

```text
python tools/apply_stock_battery_patch.py <stock-player> <output-player>
```

The input must be the stock `HgrmMediaPlayerApp` with SHA-256:

```text
f515f75e48e84460c18707e5408c6c09c26a77a13deccdee23e220dc81f49124
```

## Install

The player can be restored on boot from the stock app copies on this device.
Patch all three:

- `/system/vendor/sony/bin/HgrmMediaPlayerApp`
- `/system/vendor/sony/bin/HgrmMediaPlayerApp_vendor`
- `/system/etc/.mod/HgrmMediaPlayerApp_n`

Install the output over each file with mode `755`, owner `root:2000`, then
`sync`. The launch script is:

- `/system/vendor/rockbox-zx300/hgrm-bridge-launch.sh`
- source: `tools/hgrm_bridge_launch_remix_probe.sh`

A reboot is required for the embedded QML changes to take effect.
