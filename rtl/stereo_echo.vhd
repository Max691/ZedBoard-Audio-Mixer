library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.mixer_registers.all;

entity stereo_echo is
    generic (delay_frames : positive := echo_delay_frames);
    port (
        clk, resetn, enable, input_valid : in std_logic;
        input_l, input_r : in pcm24;
        output_l, output_r : out pcm24;
        output_valid : out std_logic
    );
end entity;

architecture rtl of stereo_echo is
    subtype stereo_word is std_logic_vector(47 downto 0);
    type delay_memory is array (0 to delay_frames - 1) of stereo_word;
    signal history : delay_memory;
    signal read_index, write_index : natural range 0 to delay_frames - 1 := 0;
    signal filled : natural range 0 to delay_frames := 0;
    signal pending, add_echo : std_logic := '0';
    signal dry_l, dry_r : pcm24 := (others => '0');
    signal delayed : stereo_word;
begin
    -- Read the oldest stereo frame, then write the dry input to that slot on
    -- the following clock. This avoids dependence on RAM read/write collisions.
    assert delay_frames >= 2 severity failure;
    process (clk)
    begin
        if rising_edge(clk) then
            if resetn = '1' and pending = '1' then
                history(write_index) <= std_logic_vector(dry_l) & std_logic_vector(dry_r);
            end if;
            if resetn = '1' and input_valid = '1' then
                delayed <= history(read_index);
            end if;
        end if;
    end process;

    process (clk)
    begin
        if rising_edge(clk) then
            if resetn = '0' then
                read_index <= 0;
                write_index <= 0;
                filled <= 0;
                pending <= '0';
                add_echo <= '0';
                output_valid <= '0';
                output_l <= (others => '0');
                output_r <= (others => '0');
            else
                pending <= input_valid;
                output_valid <= pending;
                if input_valid = '1' then
                    dry_l <= input_l;
                    dry_r <= input_r;
                    write_index <= read_index;
                    if read_index = delay_frames - 1 then
                        read_index <= 0;
                    else
                        read_index <= read_index + 1;
                    end if;

                    -- The RAM keeps filling in bypass. After reset the old RAM
                    -- contents are ignored until the whole ring has been written.
                    add_echo <= '0';
                    if filled = delay_frames then
                        add_echo <= enable;
                    else
                        filled <= filled + 1;
                    end if;
                end if;

                if pending = '1' then
                    if add_echo = '1' then
                        output_l <= saturated(resize(dry_l, wide_pcm'length) +
                            resize(shift_right(signed(delayed(47 downto 24)), 2), wide_pcm'length));
                        output_r <= saturated(resize(dry_r, wide_pcm'length) +
                            resize(shift_right(signed(delayed(23 downto 0)), 2), wide_pcm'length));
                    else
                        output_l <= dry_l;
                        output_r <= dry_r;
                    end if;
                end if;
            end if;
        end if;
    end process;
end architecture;
