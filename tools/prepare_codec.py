#!/usr/bin/env python3
"""Stage and adapt the pinned Lab 4 codec without editing the original."""
from pathlib import Path
import shutil
import sys


def change(path, old, new):
    """Refuse to patch a different or already modified codec revision."""
    contents = path.read_text()
    if contents.count(old) != 1:
        raise ValueError(f"{path}: expected exactly one matching source fragment")
    path.write_text(contents.replace(old, new))


source, dest = map(Path, sys.argv[1:3])
dest.mkdir(parents=True, exist_ok=True)
for path in (source / "hdl").glob("*.vhd"):
    if path.name != "audio_testbench.vhd":
        shutil.copyfile(path, dest / path.name)

# The PS already supplies a buffered 100 MHz clock.
clock = dest / "clocking.vhd"
change(clock, "  clkin1_buf : IBUFG\n  port map\n   (O => clkin1,\n    I => CLK_100);",
       "  clkin1 <= CLK_100;")
# Latch the pair after the right word so both channels belong to one frame.
i2s = dest / "i2s_data_interface.vhd"
change(i2s, "if i2s_lr = '1' and i2s_lr_last = '0' then",
       "if i2s_lr = '0' and i2s_lr_last = '1' then")

top = dest / "audio_top.vhd"
change(top, "   signal new_sample_100: std_logic;    -- new_samples signal in the 100 MHz domain",
       "   signal frame_ready_48 : std_logic;\n"
       "   signal ready_meta, ready_sync, ready_previous : std_logic := '0';\n"
       "   signal new_sample_100 : std_logic := '0';\n"
       "   attribute ASYNC_REG : string;\n"
       "   attribute ASYNC_REG of ready_meta, ready_sync : signal is \"TRUE\";")
change(top, "   signal sample_clk_48k_d1_48, sample_clk_48k_d2_48, sample_clk_48k_d3_48: std_logic;          -- delay and synchronization registers for the sample clock (48k)\n   signal sample_clk_48k_d4_100, sample_clk_48k_d5_100, sample_clk_48k_d6_100 : std_logic;",
       "   signal lr_meta, lr_sync : std_logic := '0';\n"
       "   attribute ASYNC_REG of lr_meta, lr_sync : signal is \"TRUE\";")
change(top, "STD_LOGIC_VECTOR(23 downto 0);      -- for CDC 100 -> 48 Mhz freeze registers",
       "STD_LOGIC_VECTOR(23 downto 0) := (others => '0');")
change(top, "new_sample => open,          -- new_sample is generated in the correct clock domain",
       "new_sample => frame_ready_48,")
contents = top.read_text()
start = contents.index("    -- 1) generation of new_sample")
end = contents.index("    -- 2) hphone audio data", start)
top.write_text(contents[:start] + """    -- The I2S receiver freezes both words before this pulse crosses to 100 MHz.
    -- The pulse lasts a full 48 MHz cycle, over twice the 100 MHz period.
    process (clk_100)
    begin
        if rising_edge(clk_100) then
            ready_meta <= frame_ready_48;
            ready_sync <= ready_meta;
            ready_previous <= ready_sync;
            new_sample_100 <= ready_sync and not ready_previous;
            new_sample <= new_sample_100;
            lr_meta <= AC_GPIO3;
            lr_sync <= lr_meta;
            sample_clk_48k <= lr_sync;
        end if;
    end process;

""" + contents[end:])
xdc = (source / "constraints" / "zed_audio.xdc").read_text()
(dest.parent / "zed_audio.xdc").write_text(
    "\n".join(line for line in xdc.splitlines()
              if "clk_100" not in line and not line.startswith("set_false_path")) + "\n"
)
