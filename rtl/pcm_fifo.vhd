library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.mixer_registers.all;

entity pcm_fifo is
    generic (depth : positive := 4096; prefill : positive := 1024);
    port (
        clk, resetn, clear : in std_logic;
        push : in std_logic;
        data_in : in pcm24;
        sample_tick : in std_logic;
        data_out : out pcm24;
        level : out natural range 0 to depth;
        playing : out std_logic;
        underruns, overflows : out unsigned(31 downto 0)
    );
end entity;

architecture rtl of pcm_fifo is
    type sample_memory is array (0 to depth - 1) of pcm24;
    signal memory : sample_memory;
    signal read_address, write_address : natural range 0 to depth - 1 := 0;
    signal count : natural range 0 to depth := 0;
    signal active : std_logic := '0';
    signal enqueue, dequeue, flush : std_logic;
    signal ram_data : pcm24;
    signal read_valid : std_logic := '0';
    signal missed, rejected : unsigned(31 downto 0) := (others => '0');

    -- Wrap at depth even if the FIFO size is not a power of two.
    function next_address(address : natural) return natural is
    begin
        if address = depth - 1 then return 0; end if;
        return address + 1;
    end function;
begin
    assert prefill <= depth severity failure;
    flush <= clear or not resetn;
    enqueue <= '1' when push = '1' and count < depth and flush = '0' else '0';
    -- After an underrun, wait for prefill again before resuming playback.
    dequeue <= '1' when sample_tick = '1' and flush = '0' and
        ((active = '1' and count > 0) or count >= prefill) else '0';
    level <= count;
    playing <= active;
    underruns <= missed;
    overflows <= rejected;
    data_out <= ram_data when read_valid = '1' else (others => '0');

    -- Separate synchronous read and write enables permit block RAM inference.
    process (clk)
    begin
        if rising_edge(clk) then
            if enqueue = '1' then memory(write_address) <= data_in; end if;
            if dequeue = '1' then ram_data <= memory(read_address); end if;
            read_valid <= dequeue;
        end if;
    end process;

    process (clk)
    begin
        if rising_edge(clk) then
            if flush = '1' then
                read_address <= 0;
                write_address <= 0;
                count <= 0;
                active <= '0';
                missed <= (others => '0');
                rejected <= (others => '0');
            else
                if enqueue = '1' then
                    write_address <= next_address(write_address);
                elsif push = '1' then
                    rejected <= rejected + 1;
                end if;
                if dequeue = '1' then
                    read_address <= next_address(read_address);
                    active <= '1';
                elsif sample_tick = '1' and active = '1' then
                    missed <= missed + 1;
                    active <= '0';
                end if;
                if enqueue = '1' and dequeue = '0' then
                    count <= count + 1;
                elsif dequeue = '1' and enqueue = '0' then
                    count <= count - 1;
                end if;
            end if;
        end if;
    end process;
end architecture;
