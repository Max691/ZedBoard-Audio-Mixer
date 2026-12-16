library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.mixer_registers.all;

entity stereo_mixer is
    port (
        clk, resetn, frame : in std_logic;
        line_l, line_r, udp_mono : in pcm24;
        line_control, udp_control : in source_control;
        mixed_l, mixed_r : out pcm24;
        mixed_valid : out std_logic
    );
end entity;

architecture rtl of stereo_mixer is
    signal line_out_l, line_out_r, udp_out : wide_pcm;
    signal processing_steps : std_logic_vector(2 downto 0) := (others => '0');
begin
    left_channel : entity work.audio_channel
        port map (clk, resetn, frame, line_l, line_control, line_out_l);
    right_channel : entity work.audio_channel
        port map (clk, resetn, frame, line_r, line_control, line_out_r);
    network_channel : entity work.audio_channel
        port map (clk, resetn, frame, udp_mono, udp_control, udp_out);

    process (clk)
    begin
        if rising_edge(clk) then
            if resetn = '0' then
                processing_steps <= (others => '0');
                mixed_valid <= '0';
                mixed_l <= (others => '0');
                mixed_r <= (others => '0');
            else
                -- Delay the frame pulse through filter, band selection and gain.
                processing_steps <= processing_steps(1 downto 0) & frame;
                mixed_valid <= processing_steps(2);
                if processing_steps(2) = '1' then
                    mixed_l <= saturated(line_out_l + udp_out);
                    mixed_r <= saturated(line_out_r + udp_out);
                end if;
            end if;
        end if;
    end process;
end architecture;
