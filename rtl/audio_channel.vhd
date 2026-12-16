library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.mixer_registers.all;

entity audio_channel is
    port (
        clk, resetn, frame : in std_logic;
        sample_in : in pcm24;
        settings : in source_control;
        sample_out : out wide_pcm
    );
end entity;

architecture rtl of audio_channel is
    constant fractional_bits : natural := 12;
    subtype filter_state is signed(23 + fractional_bits downto 0);
    signal low_state, upper_state : filter_state := (others => '0');
    signal sampled : std_logic := '0';
    signal selected : std_logic := '0';
    signal input_register : pcm24 := (others => '0');
    signal settings_register : source_control := default_control;
    signal selected_bands : wide_pcm := (others => '0');
    signal gain : signed(9 downto 0) := (others => '0');
    signal product : signed(37 downto 0) := (others => '0');
begin
    process (clk)
        variable input_fixed : filter_state;
        variable difference : signed(filter_state'length downto 0);
        variable input_pcm, low_pcm, upper_pcm : wide_pcm;
    begin
        if rising_edge(clk) then
            if resetn = '0' then
                low_state <= (others => '0');
                upper_state <= (others => '0');
                sampled <= '0';
                selected <= '0';
                product <= (others => '0');
            else
                sampled <= frame;
                selected <= sampled;
                if frame = '1' then
                    -- The two low-pass filters use coefficients 1/32 and 1/4.
                    input_fixed := shift_left(resize(sample_in, filter_state'length), fractional_bits);
                    difference := resize(input_fixed, difference'length) - resize(low_state, difference'length);
                    low_state <= low_state + resize(shift_right(difference, 5), low_state'length);
                    difference := resize(input_fixed, difference'length) - resize(upper_state, difference'length);
                    upper_state <= upper_state + resize(shift_right(difference, 2), upper_state'length);
                    input_register <= sample_in;
                    settings_register <= settings;
                end if;
                if sampled = '1' then
                    input_pcm := resize(input_register, wide_pcm'length);
                    low_pcm := resize(shift_right(low_state, fractional_bits), wide_pcm'length);
                    upper_pcm := resize(shift_right(upper_state, fractional_bits), wide_pcm'length);
                    -- Mid is the difference of the low-pass outputs. High is the remainder.
                    case settings_register(11 downto 9) is
                        when "001" => selected_bands <= low_pcm;
                        when "010" => selected_bands <= upper_pcm - low_pcm;
                        when "011" => selected_bands <= upper_pcm;
                        when "100" => selected_bands <= input_pcm - upper_pcm;
                        when "101" => selected_bands <= input_pcm - (upper_pcm - low_pcm);
                        when "110" => selected_bands <= input_pcm - low_pcm;
                        when "111" => selected_bands <= input_pcm;
                        when others => selected_bands <= (others => '0');
                    end case;
                    gain <= signed('0' & settings_register(8 downto 0));
                end if;
                if selected = '1' then
                    product <= selected_bands * gain;
                end if;
            end if;
        end if;
    end process;
    sample_out <= resize(shift_right(product, 8), sample_out'length);
end architecture;
