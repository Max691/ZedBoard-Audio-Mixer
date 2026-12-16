# ZedBoard audio mixer

Max Pörner · IAS0550 · TalTech

The FPGA mixes stereo line-in with a mono UDP stream at 48 kHz. Each source
has its own gain and three selectable frequency bands. The optional echo
adds a delayed copy of the mix after 100 ms. Linux receives the packets,
feeds the FPGA FIFO over AXI and updates the OLED.

## Open the project in Vivado

Use Vivado 2020.1.1 on Linux with the ZedBoard board files (Avnet 1.4),
Python 3 and Git. From the repository root, fetch the codec once.

```sh
mkdir -p external
git clone https://github.com/ems-kl/zedboard_audio.git external/zedboard_audio
git -C external/zedboard_audio checkout 5abed0755aeaca40019494adf9cb524eed362753
```

Start Vivado from the repository root with no project open. In its Tcl Console run

```tcl
source vivado/mixer_project.tcl
```

The adapted Vivado export packages the codec, restores the block design
and generates the HDL wrapper. It leaves `mixer_soc` open for inspection.
To continue later, open `build/mixer/vivado/mixer.xpr` or run the same
command again with no project open.

## Build the board image

1. In Vivado, select **Generate Bitstream** and allow synthesis and implementation.
2. Open the implemented design. Use **File → Export → Export Hardware**,
   include the bitstream and save the XSA as `build/mixer/export/mixer.xsa`.
3. Run the following in a Linux terminal from the repository root.
   Load the Vivado and Vitis 2020.1.1 environment first. You also need Make,
   GCC, the ARM hard-float compiler with static libc and the device tree
   compiler with fdtget and fdtput.

```sh
cp build/mixer/vivado/mixer.runs/impl_1/mixer_soc_wrapper.bit build/mixer/export/mixer.bit
make -C linux CC=arm-linux-gnueabihf-gcc LDFLAGS=-static
git clone https://github.com/Xilinx/device-tree-xlnx.git external/device-tree-xlnx
git -C external/device-tree-xlnx checkout 252758eb1f09bd2f85572f6447060636b79367ad
```

Copy the ZedBoard bootloaders from the course Lab 3 setup into
`external/FSBL.elf` and `external/u-boot.elf`. The build checks the PS7
settings against the Lab 3 configuration before reusing the bootloader.

```sh
bash tools/build_boot.sh external/device-tree-xlnx
cp build/linux/mixer tools/start_mixer.sh build/sd-image/
```

Copy the contents of `build/sd-image/` to the FAT boot partition along with
`uImage`, `uramdisk.image.gz` and the matching `uio_pdrv_genirq.ko` from
Lab 3 (kernel `5.10.0-soc-labs+`). Keep the original module and kernel together.

## Run on the board

Boot from SD, configure Ethernet for the sender's network and run
`sh start_mixer.sh s16le` as root from the mounted boot partition.
The default UDP port is 7891. An optional second argument changes the port.

- `s16le` and `s16be` expect 512 signed 16-bit samples per packet.
- `s32le24` and `s32be24` expect 64 signed 24-bit samples extended to 32 bits.

Connect headphones and a stereo line source. Both gains start at 64
(256 is unity). LD0 indicates UDP playback. Try these console commands.

```text
gain line 80
gain udp 64
bands line 7
bands udp 3
echo on
status
echo off
quit
```

Band bits are 1 for low, 2 for mid and 4 for high. Add them to combine
bands. A value of 7 passes the original signal and 0 mutes the source.

## Sources

- The Zynq base design and boot setup follow IAS0550 Lab 3.
- The Lab 4 [codec by Stefan Scholl](https://github.com/ems-kl/zedboard_audio/tree/5abed0755aeaca40019494adf9cb524eed362753)
  builds on Mike Field's Hamsterworks design. `tools/prepare_codec.py`
  adapts a local copy for the PS clock, stereo frame timing and clock crossing.
  The upstream revision has no separate licence file.
- OLED wiring and power sequence follow the [Avnet constraints](https://github.com/Avnet/hdl/blob/master/Boards/ZEDBOARD/zedboard_master_XDC_RevC_D_v2.xdc)
  and [Digilent OLED controller](https://github.com/Digilent/Zedboard-OLED/blob/master/src/hdl/OLEDCtrl.v).
