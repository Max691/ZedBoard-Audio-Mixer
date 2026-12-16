library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

package mixer_registers is
    -- Byte offsets in the 64 KiB AXI aperture.
    constant reg_id             : natural := 16#00#;
    constant reg_fifo_data      : natural := 16#04#;
    constant reg_fifo_level     : natural := 16#08#;
    constant reg_underruns      : natural := 16#0C#;
    constant reg_overflows      : natural := 16#10#;
    constant reg_fifo_clear     : natural := 16#14#;
    constant reg_line_control   : natural := 16#18#;
    constant reg_udp_control    : natural := 16#1C#;
    constant reg_oled           : natural := 16#20#;
    constant reg_line_left      : natural := 16#24#;
    constant reg_line_right     : natural := 16#28#;
    constant reg_sample_count   : natural := 16#2C#;
    constant reg_echo_control   : natural := 16#30#;
    constant echo_delay_frames  : positive := 4800;
    constant mixer_id           : std_logic_vector(31 downto 0) := x"4D495802";
    subtype pcm24 is signed(23 downto 0);
    subtype wide_pcm is signed(27 downto 0);
    subtype source_control is std_logic_vector(11 downto 0);
    constant default_control : source_control := "111" & "001000000"; -- bypass, gain 64/256
    -- Clamp to the codec range to prevent wraparound when both inputs peak.
    function saturated(sample : wide_pcm) return pcm24;
end package;

package body mixer_registers is
    function saturated(sample : wide_pcm) return pcm24 is
    begin
        if sample > 8388607 then return to_signed(8388607, pcm24'length); end if;
        if sample < -8388608 then return to_signed(-8388608, pcm24'length); end if;
        return resize(sample, pcm24'length);
    end function;
end package body;
