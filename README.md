# OpenWrt for the TP-Link Archer BE550 v2

OpenWrt source tree with board support for the **TP-Link Archer BE550 v2**
(Wi-Fi 7, Qualcomm IPQ5332). The **Archer BE9300 v2** shares the board and
has its own profile in the same tree.

Target: `qualcommbe/ipq53xx`, kernel 6.18.

> [!CAUTION]
> **Experimental community port — validated on one BE550 v2.0 unit.**
> The UART/TFTP install path below, slot 1 NAND cold boot, LAN/WAN (at
> 1 Gbps), tri-band Wi-Fi with the stock Q6 1.4/QCN firmware, and the LED
> daemon were verified on a physical BE550 v2.0.0. Sysupgrade, the stock
> web-UI install path and the BE9300 v2 profile are **not** hardware
> tested. Keep the stock firmware in the other slot and use UART; a
> failed install can leave the router unbootable without serial recovery.

> [!NOTE]
> Most of this port was written with an AI assistant; the bring-up
> results above were measured on hardware. See
> [PROVENANCE.md](docs/be550-v2/PROVENANCE.md). Problems with this tree
> go to [its issues](https://github.com/AKoo7/openwrt-be550v2/issues),
> not to the OpenWrt project. Pre-built images are attached to the
> [GitHub releases](https://github.com/AKoo7/openwrt-be550v2/releases).

> [!WARNING]
> Unofficial community port. Not affiliated with, endorsed by, or supported
> by TP-Link or the OpenWrt project. No warranty of any kind. Installing
> third-party firmware can void the hardware warranty.

This is for **hardware version 2** only. The Archer BE550 v1 is a
different board.

Upstream repository: <https://github.com/sopanatx/openwrt-be550v2>
(branch `main`). Release fork: <https://github.com/AKoo7/openwrt-be550v2>.
It is a fork of the Flint 3 tree; the other branches and the tags come
from that project.

## Supported models

| Model on the label | Hardware version | LAN ports | Build profile | State |
|---|---|---|---|---|
| Archer BE550 | Ver 2.0, 2.6, 2.26 | 4x 2.5G | `tplink_archer-be550-v2` | verified on v2.0.0 (see Status) |
| Archer BE9300 | Ver 2.0 | 1x 2.5G + 3x 1G | `tplink_archer-be9300-v2` | builds, untested, more risk |

How to find your model:

- Read the label under the router: model name and "Ver".
- Count the LAN jacks marked 2.5G. Four: BE550 v2. One: BE9300 v2.
- In the stock web UI: Advanced > System > Firmware Update shows
  "Hardware Version".

TP-Link uses one firmware file for both models
(`be550v2-be9300v2-up-all-ver...`), but the LAN hardware is different.
Each OpenWrt image lists only its own model, so the stock web UI rejects
the image of the other model.

Regions that the web UI image accepts. This is the list in the stock
firmware 1.3.3; no region was tested:

| Model | Regions (code in the stock support list) |
|---|---|
| Archer BE550 v2.0 | US, EU, CA, AU, JP, KR, SG, AS |
| Archer BE550 v2.6, v2.26 | US |
| Archer BE9300 v2.0 | US |

If the stock web UI refuses the image on your unit, do not force it.
Open an issue with the model, version and region of the label.

Not supported:

- **Archer BE550 v1** and **Archer BE9300 v1**: a different platform
  (IPQ9554). See [openwrt/openwrt#25470](https://github.com/openwrt/openwrt/pull/25470).
- Other TP-Link Wi-Fi 7 models (BE800, BE805, Deco BE series).
- The **GL.iNet Flint 3**, the device of the base tree: use
  [perceival/openwrt-flint3](https://github.com/perceival/openwrt-flint3).
  The Flint 3 profiles are still in this tree but are not maintained here.

## Hardware

| Block | Detail |
|---|---|
| SoC | Qualcomm IPQ5332, 4x Cortex-A53, reference design AP-MI01.6 |
| RAM | 1 GiB DDR4 (measured; stock DTS says 512 MiB, U-Boot fills `memory@40000000` from SMEM) |
| Flash | 128 MiB SPI NAND, two firmware slots (A/B) |
| Wi-Fi 2.4 GHz | IPQ5332 internal radio, ath12k (AHB) |
| Wi-Fi 5 + 6 GHz | one QCN9224 (QCN9274 family), dual-MAC, ath12k (PCIe) |
| WAN | 2.5G, Realtek RTL8221B |
| LAN, BE550 v2 | 4x 2.5G, Realtek RTL8372 switch (DSA, `kmod-rtl837x-dsa`) |
| LAN, BE9300 v2 | RTL8367D-family switch (ID 0x6642) + second RTL8221B |
| USB | 1x USB 3.0 |
| LED | RGB LED driven by a microcontroller on I2C (address 0x50) |
| Buttons | reset, WPS, Wi-Fi, LED |
| UART | 115200 8N1 |

Full map (partitions, GPIOs, switch setup, LED protocol, stock upgrade
format): [docs/be550-v2/HARDWARE.md](docs/be550-v2/HARDWARE.md).
Stock device trees: [docs/be550-v2/stock/](docs/be550-v2/stock/).

## Status

Verified on a physical Archer BE550 v2.0.0 unless marked otherwise.
"Built" means the code is in the image and was checked against stock data
or stock code, but not exercised on the hardware.

| Feature | State | Note |
|---|---|---|
| Image build (both models) | Built | BE550 v2 image tested |
| Stock web UI accepts the image | Not tested | header, MD5, support list and version checked against the stock upgrade tool only |
| Boot | Verified | TFTP initramfs and NAND slot 1 cold boot; U-Boot uses `config@BE550_2_0_0` |
| WAN 2.5G | Verified | link/DHCP/internet verified at 1 Gbps against a 1G peer; 2.5G link rate not yet tested |
| LAN switch, BE550 v2 | Verified | RTL8372N reset via GPIO 30, bidirectional traffic on LAN, 10G CPU link |
| LAN port order, BE550 v2 | Built | from the stock configuration; not every jack individually labelled on a cable test |
| LAN switch, BE9300 v2 | Built | unmanaged, see below; not hardware tested |
| Wi-Fi 2.4 / 5 / 6 GHz | Verified | stock Q6 1.4 + QCN firmware; three APs up on `phy0` |
| Wi-Fi MAC addresses, calibration | Built | read from the stock partitions |
| LED | Verified | `be550v2-ledd` priority/mutex/RGB CRC/night/button/Wi-Fi polling; MCU v1.1.0-20250909 queried |
| Buttons, USB | Built | reset/WPS/Wi-Fi/LED GPIO keys and USB3 in DTS; LED button toggle verified |
| sysupgrade (A/B slots) | Not tested | use the UART/TFTP install path below for now |
| Return to stock | Verified | stock slot 0 boots; `tp_boot_idx` selects slot |

### Wi-Fi firmware

The BE550 v2 needs stock Q6 firmware 1.4 (TP-Link-signed) and the stock
QCN firmware plus `license.pfm`; the early WMI thermal-config send fixes
a Q6 1.4 crash at ~1.1 s after core start.

Both Wi-Fi chips check the signature of their firmware, and the upstream
firmware that OpenWrt ships is refused:

| Chip | Stock firmware | OpenWrt firmware |
|---|---|---|
| IPQ5332 Q6 (2.4 GHz) | TP-Link certificate chain (1.4) | Qualcomm (1.6) rejected with `wcss_reset failed (-22)` |
| QCN9274 family (5 + 6 GHz) | Qualcomm production root | Qualcomm test root rejected at BHI |

The three radios are linked for MLO, so if one firmware is refused, no
band comes up. The v2 needs the stock firmware for both chips; the early
WMI thermal-config send in ath12k and the OEM-license/secure-PIL patches
in this tree make the stock TP-Link-signed images load.

The stock firmware cannot be redistributed. The image takes it from your
own router instead, without user action:

1. A preinit hook runs `be550v2-stock-wifi-fw install all` before ath12k
   probes (on squashfs+overlay NAND boots it runs again after
   `mount_root()` makes `/etc` writable). It copies the stock Q6/QCN
   firmware (including `license.pfm`) from the stock slot to
   `/etc/be550v2` (about 15 MB) and installs it under `/lib/firmware`.
   **Keep the stock slot intact** until it has been copied off; if both
   slots are erased, Wi-Fi firmware is lost.
2. `be550v2-wifi-check` runs at each boot as a fallback. If no Wi-Fi
   device appears in 180 seconds, it changes to the next firmware set and
   reboots:

   | Set | 2.4 GHz | 5 + 6 GHz |
   |---|---|---|
   | `upstream` | OpenWrt | OpenWrt |
   | `stock-qcn` | OpenWrt | stock |
   | `stock-all` | stock | stock |
   | `stock-q6` | stock | OpenWrt |

3. After the last set it restores the OpenWrt firmware and stops. The
   kernel log of each failed set is in `/etc/be550v2/wifi-fail.log`.

So the first boot can take up to three extra reboots, about 4 minutes
each. State: `cat /etc/be550v2/wifi-fw-state` (for example
`stock-qcn-ok`). Manual control:

```sh
be550v2-stock-wifi-fw status
be550v2-stock-wifi-fw install qcn      # all | q6 | qcn
be550v2-stock-wifi-fw remove
```

Verified: on a NAND cold boot the preinit hook installed the stock Q6 1.4
and QCN firmware, `q6wcss` started, `/sys/class/ieee80211/phy0` appeared,
and `/etc/be550v2/wifi-fw-state` showed `upstream-ok`. With the country
set to `US`, the three APs came up on 2.4 GHz ch1 20 MHz, 5 GHz ch36
80 MHz and 6 GHz ch1 5955 MHz 80 MHz; MLO remains off by default (as in
stock). When the image runs from RAM (initramfs), the check does not
reboot; use the commands above and reload the ath12k modules.

### Archer BE9300 v2

No Linux driver supports this board's LAN switch with two SerDes ports.
The image does this instead:

- `kmod-be9300v2-switch` checks the chip ID, then replays the 602 register
  writes of the stock firmware for the switch, and the stock setup of the
  LAN1 PHY. The list came from running the stock switch code in a harness
  ([contrib/ssdk-harness](contrib/ssdk-harness)).
- The switch is unmanaged: one `lan` interface, all four LAN jacks in one
  segment, no link state, VLAN or statistics per port.
- `be9300v2-lan-rescue`: 3 minutes after boot, if no frame arrived on
  `lan` and WAN has no IPv4 address, the WAN jack joins `br-lan` until the
  next reboot. A PC on the WAN jack then reaches 192.168.1.1 even if the
  switch setup failed.

This model carries more risk than the BE550 v2. Check after install:
`dmesg | grep -i be9300v2` and `logread | grep rescue`.

## Build

Build on Linux (Debian or Ubuntu), or in a container. Do not build as
root. On macOS use Docker, with the tree on a Linux volume: the build
needs a case-sensitive file system.

Packages on Debian 12:

```sh
sudo apt install build-essential clang flex bison g++ gawk gcc-multilib \
  g++-multilib gettext git libncurses-dev libssl-dev python3-setuptools \
  python3-dev rsync swig unzip zlib1g-dev file wget zstd
```

(`gcc-multilib` and `g++-multilib` do not exist on arm64 hosts; leave
them out there.)

```sh
git clone https://github.com/AKoo7/openwrt-be550v2.git
cd openwrt-be550v2
./scripts/feeds update -a
./scripts/feeds install -a
cp configs/be550-v2.diffconfig .config      # or configs/be9300-v2.diffconfig
make defconfig
make -j"$(nproc)"
```

Set the kernel build identity in `.config` before the first kernel build
so release images do not leak your local user/hostname in `uname -a`:

```sh
sed -i 's/^CONFIG_KERNEL_BUILD_USER=.*/CONFIG_KERNEL_BUILD_USER="openwrt"/; \
        s/^CONFIG_KERNEL_BUILD_DOMAIN=.*/CONFIG_KERNEL_BUILD_DOMAIN="openwrt"/' .config
make defconfig
```

The two `diffconfig` files select the device and LuCI. Use
`make menuconfig` to add packages.

A tree holds one device at a time. To change the model, delete `.config`,
copy the other `diffconfig` and run `make defconfig` again. (If you edit
`.config` by hand, remove the `CONFIG_PACKAGE_kmod-rtl837x-dsa` and
`CONFIG_PACKAGE_kmod-be9300v2-switch` lines, or the switch driver of the
other model stays selected.)

Images are in `bin/targets/qualcommbe/ipq53xx/`:

| File | Use |
|---|---|
| `*-initramfs.itb` | boots from RAM over TFTP, writes nothing to flash (needs UART) |
| `*-squashfs-factory.ubi` | raw UBI image of one firmware slot, flashed with `ubiformat` |
| `*-squashfs-sysupgrade.bin` | future upgrades from OpenWrt (not yet tested; see Install) |
| `*-squashfs-web-ui-factory.bin` | stock web-UI upload attempt (not yet tested; see Install) |

## Install

The validated install path uses UART + TFTP to run an initramfs (no flash
write), backs up all MTD partitions, writes the raw UBI image into the
**inactive** `rootfs_1` slot (leaving stock in `rootfs`), and sets the
U-Boot slot selector. It does **not** overwrite the stock slot.

### Before you start

- USB-UART adapter at **115200 8N1** (connect GND, RX, TX; measure the
  board's TX level first, never connect VCC blindly). Without UART there
  is no known recovery path.
- Ethernet cable from the router LAN (lan1–lan4) to the host; host TFTP
  server reachable at `192.168.50.1` with the initramfs file in its root.
- `-initramfs.itb` and `-squashfs-factory.ubi` from the
  [releases](https://github.com/AKoo7/openwrt-be550v2/releases) (or built
  as above). Verify the SHA-256 sums.
- The unit must still have stock firmware in its active slot (`rootfs`,
  mtd12). Do not erase or overwrite both slots.

### A. Back up, then boot the RAM initramfs

1. Power-cycle and stop U-Boot at `Hit any key to stop autoboot` (send a
   space) to reach the `IPQ5332#` prompt. The stock U-Boot prompt accepts
   these runtime commands (nothing is saved to NAND):

   ```
   setenv ipaddr 192.168.50.2
   setenv serverip 192.168.50.1
   setenv netmask 255.255.255.0
   ping 192.168.50.1
   tftpboot 0x46000000 openwrt-qualcommbe-ipq53xx-tplink_archer-be550-v2-initramfs.itb
   bootm 0x46000000#config@BE550_2_0_0
   ```

   The image runs entirely from RAM; a power cycle returns to stock.
2. OpenWrt comes up at `192.168.1.1` on LAN (SSH `root`, blank password).
   **Back up every MTD partition** and copy the files off the router:

   ```sh
   cat /proc/mtd
   for n in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15 16; do
     dd if=/dev/mtd$n bs=131072 of=/tmp/mtd$n.bin
   done
   sha256sum /tmp/mtd*.bin
   ```

   Copy the 17 files + hashes to your host. `mtd10` (ART calibration) and
   `mtd14` (tp_data factory data) are unique to your unit.

### B. Flash the inactive slot (`rootfs_1`, mtd13)

1. Copy `*-squashfs-factory.ubi` to `/tmp/factory.ubi` on the router and
   verify its sha256.
2. Confirm the partition table names (`mtd12` = `rootfs`, `mtd13` =
   `rootfs_1`) and format/write the inactive slot:

   ```sh
   ubiformat /dev/mtd13 -s 2048 -O 2048 -y -f /tmp/factory.ubi
   ```

   Expected UBI volumes on mtd13: `kernel`, `rootfs`, `rootfs_data`
   (`ubiattach -m 13` then check `/sys/class/ubi/ubi*/name`; detach when
   done).
3. Check the U-Boot environment reads cleanly (`fw_printenv` must show no
   CRC error), then select slot 1:

   ```sh
   fw_setenv tp_boot_idx 1
   fw_printenv tp_boot_idx
   sync
   ```

   Do **not** run `fw_setenv` if `fw_printenv` reports a bad CRC or
   cannot read the environment. The validated factory environment keys
   were `config_name`, `tp_bootargs`, `sbl_updated`; the selector key is
   `tp_boot_idx`.
4. Cold boot / power-cycle. U-Boot should print `Find boot alter flag!`
   and `curent index: 1, next:0` and boot the FIT from `rootfs_1`.
   First boot takes ~30–45 s. SSH to `192.168.1.1` and check:

   ```sh
   uname -a                 # Linux 6.18.39 ... aarch64
   cat /proc/cmdline        # ubi.mtd=rootfs_1 ... root=/dev/ubiblock0_1
   cat /sys/class/net/wan/speed
   cat /etc/be550v2/wifi-fw-state   # upstream-ok
   ls /sys/class/ieee80211/
   ip -br link
   ```

   The preinit hook copies the stock Q6/QCN Wi-Fi firmware from the stock
   slot before ath12k loads; keep the stock slot intact.

### Other install / upgrade paths

- **Stock web-UI upload** (`*-squashfs-web-ui-factory.bin`): **not
  tested** on hardware. The stock updater writes the inactive slot; UART
  recovery is still required. Prefer the UART/TFTP path above.
- **sysupgrade from OpenWrt** (`*-squashfs-sysupgrade.bin`): **not yet
  tested**; do not rely on it for now.

### Return to stock

The stock slot 0 remains untouched. Select it with:

```sh
fw_setenv tp_boot_idx 0     # or from U-Boot prompt: setenv tp_boot_idx 0; bootipq
```

and cold boot; stock firmware comes back at `192.168.0.1`. (At the U-Boot
prompt, `setenv` without `saveenv` changes the selector for this boot
only.) Do not overwrite the stock slot until rollback has been tested.

## LED

`be550v2-ledd` implements the stock LED MCU state machine (priority,
mutex, duration, keep, night mode, RGB frames, Wi-Fi and WAN polling,
button toggle). The CLI can send events or set colours:

```sh
be550v2-led send INTERNET_UP         # ubus led event / stock status byte
be550v2-led status internet-up       # alias for the stock status name
be550v2-led on ff8800                # static colour, RRGGBB
be550v2-led rgb breathing 0000ff 000000 2
be550v2-led off
be550v2-led toggle                   # same as the LEDs button
```

Boot, WAN up/down, reboot and sysupgrade hook the stock status events.

## Reports wanted

The most useful things, in this order:

1. Stock boot log over UART, and `printenv` from U-Boot.
2. Boot log of the `initramfs.itb` image.
3. After a boot, the output of:

   ```sh
   dmesg | grep -iE 'ath12k|rtl837|be9300v2|ppe|i2c|ubi'
   cat /etc/be550v2/wifi-fw-state
   iw dev
   ip -br link
   ```

4. Which LAN jack is which interface (`lan1`..`lan4`), and whether the
   LED commands above work.

Use the
[Hardware test report](https://github.com/sopanatx/openwrt-be550v2/issues/new?template=hardware-report.yml)
issue form. Remove MAC addresses, serial
numbers and Wi-Fi keys from logs first.

## Related work

No other OpenWrt port for the hardware version 2 was found (November
2026). The v2 was requested in the
[OpenWrt forum](https://forum.openwrt.org/t/port-request-for-be550/251308)
and in the v1 pull request.

- **Archer BE550 v1** is a different platform (IPQ9554, QCA8084 switch,
  QCA8081 WAN PHY). Port: [openwrt/openwrt#25470](https://github.com/openwrt/openwrt/pull/25470),
  based on [#20778](https://github.com/openwrt/openwrt/pull/20778). It
  runs on hardware. Its device tree does not apply to the v2, but the
  two models share TP-Link's firmware layout. This port takes from it the
  web UI image tool (by Sidhant Goel, from the Archer BE800 v1 port
  [#20373](https://github.com/openwrt/openwrt/pull/20373)), the `tp_data`
  mount and the method for the two firmware slots, and from its test
  reports the fact that the 5/6 GHz chip needs the stock firmware.
- Reports from v1 users that probably apply to the v2 too, none checked
  here: 5 GHz works at 80 MHz but not 160 MHz on channel 36; 6 GHz works
  at 160 MHz but not 320 MHz; `wifi reload` on an MLO interface can leave
  it down (`wifi down; wifi up` recovers); a flood of ath12k messages on
  the serial console can stall Wi-Fi (lower `conloglevel`).
- The FCC photos of the v2 (FCC ID 2BH7FBE550V2) show a 1 GB DDR4 chip.
  The stock device tree and stock memory configuration say 512 MiB, but
  the unit measures 1 GiB: `/proc/device-tree/memory@40000000/reg` is
  0x40000000 + 0x40000000 and `MemTotal` is 884984 kB. U-Boot fills the
  memory node from SMEM; no static `/memory` node is added in the DTS.

## Where the port is

| Path | Content |
|---|---|
| `target/linux/qualcommbe/dts/ipq5332-archer-be550-v2.dts` | device tree, BE550 v2 |
| `target/linux/qualcommbe/dts/ipq5332-archer-be9300-v2.dts` | device tree, BE9300 v2 |
| `target/linux/qualcommbe/image/ipq53xx.mk` | image recipes |
| `target/linux/qualcommbe/ipq53xx/base-files/` | network setup, MAC addresses, Wi-Fi firmware fallback, LED, sysupgrade |
| `scripts/tplink-mkimage-2023.py` | TP-Link web UI image container |
| `package/firmware/ipq-wifi/` | Wi-Fi board files |
| `package/utils/be550v2-i2cw/` | LED controller I2C helper and `be550v2-ledd` daemon |
| `package/kernel/be9300v2-switch/` | BE9300 v2 switch setup |
| `configs/be550-v2.diffconfig`, `configs/be9300-v2.diffconfig` | build configuration |
| `docs/be550-v2/` | hardware notes, stock device trees, provenance |
| `contrib/ssdk-harness/` | harness used to get the BE9300 v2 switch setup |

The port is the commits on top of `f351b9ebcb`:
`git log --oneline f351b9ebcb..`.

## Credits

- Base tree: [perceival/openwrt-flint3](https://github.com/perceival/openwrt-flint3),
  the OpenWrt port for the GL.iNet Flint 3 (GL-BE9300). It uses the same
  Qualcomm reference design, and provides the IPQ5332 target, the RTL8372
  switch driver and the ath12k work this port depends on. The other
  documents in `docs/` and `2.4GHZ-Q6-PAS-FINDINGS.md` come from that
  project and describe the Flint 3.
- Sidhant Goel: `tplink-mkimage-2023.py` (Archer BE800 v1 port).
- Patrick Lawler and Alexandru Gagniuc: Archer BE550 v1 port, the source
  of the `tp_data` mount and of the dual-slot upgrade method.
- The testers in [openwrt/openwrt#25470](https://github.com/openwrt/openwrt/pull/25470)
  and [#20778](https://github.com/openwrt/openwrt/pull/20778) for the
  UART, recovery and Wi-Fi firmware findings on the v1.
- [OpenWrt](https://openwrt.org/).

None of them reviewed or endorses this port. Details:
[docs/be550-v2/PROVENANCE.md](docs/be550-v2/PROVENANCE.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md): where to report what, what must
not be posted, and the patch rules (OpenWrt's, with `Signed-off-by`).

## License

GPL-2.0, as OpenWrt. See [COPYING](COPYING) and [LICENSES](LICENSES).
The Wi-Fi board files in `package/firmware/ipq-wifi/` and the device trees
in `docs/be550-v2/stock/` come from the TP-Link stock firmware.
