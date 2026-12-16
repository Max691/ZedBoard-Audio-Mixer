library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;
use work.mixer_registers.all;

entity mixer_axi is
    generic (fifo_depth : positive := 4096; fifo_prefill : positive := 1024);
    port (
        s_axi_aclk, s_axi_aresetn : in std_logic;
        s_axi_awaddr : in std_logic_vector(15 downto 0);
        s_axi_awprot : in std_logic_vector(2 downto 0);
        s_axi_awvalid : in std_logic;
        s_axi_awready : out std_logic;
        s_axi_wdata : in std_logic_vector(31 downto 0);
        s_axi_wstrb : in std_logic_vector(3 downto 0);
        s_axi_wvalid : in std_logic;
        s_axi_wready : out std_logic;
        s_axi_bresp : out std_logic_vector(1 downto 0);
        s_axi_bvalid : out std_logic;
        s_axi_bready : in std_logic;
        s_axi_araddr : in std_logic_vector(15 downto 0);
        s_axi_arprot : in std_logic_vector(2 downto 0);
        s_axi_arvalid : in std_logic;
        s_axi_arready : out std_logic;
        s_axi_rdata : out std_logic_vector(31 downto 0);
        s_axi_rresp : out std_logic_vector(1 downto 0);
        s_axi_rvalid : out std_logic;
        s_axi_rready : in std_logic;

        line_in_l, line_in_r : in std_logic_vector(23 downto 0);
        new_sample : in std_logic;
        hphone_l, hphone_r : out std_logic_vector(23 downto 0);
        hphone_valid : out std_logic;
        oled_sdin, oled_sclk, oled_dc, oled_res, oled_vbat, oled_vdd : out std_logic;
        led_udp : out std_logic
    );
    attribute X_INTERFACE_INFO : string;
    attribute X_INTERFACE_PARAMETER : string;
    attribute X_INTERFACE_INFO of s_axi_aclk : signal is "xilinx.com:signal:clock:1.0 s_axi_aclk CLK";
    attribute X_INTERFACE_PARAMETER of s_axi_aclk : signal is
        "ASSOCIATED_BUSIF S_AXI, ASSOCIATED_RESET s_axi_aresetn, FREQ_HZ 100000000";
    attribute X_INTERFACE_INFO of s_axi_aresetn : signal is "xilinx.com:signal:reset:1.0 s_axi_aresetn RST";
    attribute X_INTERFACE_PARAMETER of s_axi_aresetn : signal is "POLARITY ACTIVE_LOW";
end entity;

architecture rtl of mixer_axi is
    constant okay : std_logic_vector(1 downto 0) := "00";
    constant slave_error : std_logic_vector(1 downto 0) := "10";
    constant oled_off : std_logic_vector(5 downto 0) := "110000";

    signal have_address, have_data, write_pending, read_pending : std_logic := '0';
    signal write_address : natural range 0 to 65535 := 0;
    signal write_data : std_logic_vector(31 downto 0);
    signal write_strobes : std_logic_vector(3 downto 0);
    signal commit_write, push, clear, playing : std_logic;
    signal line_control, udp_control : source_control := default_control;
    signal frame_line_control, frame_udp_control : source_control := default_control;
    signal oled : std_logic_vector(5 downto 0) := oled_off;
    signal level : natural range 0 to fifo_depth;
    signal count, underruns, overflows : unsigned(31 downto 0) := (others => '0');
    signal captured_l, captured_r, udp_sample, mixed_l, mixed_r : pcm24;
    signal snapshot_r : pcm24 := (others => '0');
    signal echo_enable, mixed_valid : std_logic := '0';
    signal output_l, output_r : pcm24;
    signal frame : std_logic := '0';
begin
    s_axi_awready <= not (have_address or write_pending);
    s_axi_wready <= not (have_data or write_pending);
    s_axi_bvalid <= write_pending;
    s_axi_arready <= not read_pending;
    s_axi_rvalid <= read_pending;
    commit_write <= have_address and have_data and not write_pending;
    push <= '1' when commit_write = '1' and write_address = reg_fifo_data and write_strobes = "1111" else '0';
    clear <= '1' when commit_write = '1' and write_address = reg_fifo_clear and
        write_strobes = "1111" and write_data(0) = '1' else '0';
    led_udp <= playing;
    oled_sdin <= oled(0);
    oled_sclk <= oled(1);
    oled_dc   <= oled(2);
    oled_res  <= oled(3);
    oled_vbat <= oled(4);
    oled_vdd  <= oled(5);

    fifo : entity work.pcm_fifo
        generic map (depth => fifo_depth, prefill => fifo_prefill)
        port map (s_axi_aclk, s_axi_aresetn, clear, push, signed(write_data(23 downto 0)),
                  new_sample, udp_sample, level, playing, underruns, overflows);
    mixer : entity work.stereo_mixer
        port map (s_axi_aclk, s_axi_aresetn, frame, captured_l, captured_r, udp_sample,
                  frame_line_control, frame_udp_control, mixed_l, mixed_r, mixed_valid);

    echo : entity work.stereo_echo
        port map (s_axi_aclk, s_axi_aresetn, echo_enable, mixed_valid, mixed_l, mixed_r,
                  output_l, output_r, hphone_valid);
    hphone_l <= std_logic_vector(output_l);
    hphone_r <= std_logic_vector(output_r);

    process (s_axi_aclk)
    begin
        if rising_edge(s_axi_aclk) then
            if s_axi_aresetn = '0' then
                frame <= '0';
                captured_l <= (others => '0');
                captured_r <= (others => '0');
                frame_line_control <= default_control;
                frame_udp_control <= default_control;
                count <= (others => '0');
            else
                -- Latch settings with the frame so both channels use the same gain.
                frame <= new_sample;
                if new_sample = '1' then
                    captured_l <= signed(line_in_l);
                    captured_r <= signed(line_in_r);
                    frame_line_control <= line_control;
                    frame_udp_control <= udp_control;
                    count <= count + 1;
                end if;
            end if;
        end if;
    end process;

    process (s_axi_aclk)
    begin
        if rising_edge(s_axi_aclk) then
            if s_axi_aresetn = '0' then
                have_address <= '0';
                have_data <= '0';
                write_pending <= '0';
                s_axi_bresp <= okay;
                line_control <= default_control;
                udp_control <= default_control;
                oled <= oled_off;
                echo_enable <= '0';
            else
                -- AXI can deliver the write address and data in either order.
                if have_address = '0' and write_pending = '0' and s_axi_awvalid = '1' then
                    write_address <= to_integer(unsigned(s_axi_awaddr));
                    have_address <= '1';
                end if;
                if have_data = '0' and write_pending = '0' and s_axi_wvalid = '1' then
                    write_data <= s_axi_wdata;
                    write_strobes <= s_axi_wstrb;
                    have_data <= '1';
                end if;
                if write_pending = '1' and s_axi_bready = '1' then
                    write_pending <= '0';
                end if;
                if commit_write = '1' then
                    have_address <= '0';
                    have_data <= '0';
                    write_pending <= '1';
                    s_axi_bresp <= okay;
                    if write_strobes /= "1111" then
                        s_axi_bresp <= slave_error;
                    else
                        case write_address is
                            when reg_fifo_data | reg_fifo_clear => null;
                            when reg_line_control | reg_udp_control =>
                                if unsigned(write_data(31 downto 12)) /= 0 or unsigned(write_data(8 downto 0)) > 256 then
                                    s_axi_bresp <= slave_error;
                                elsif write_address = reg_line_control then
                                    line_control <= write_data(11 downto 0);
                                else
                                    udp_control <= write_data(11 downto 0);
                                end if;
                            when reg_oled => oled <= write_data(oled'range);
                            when reg_echo_control =>
                                if unsigned(write_data(31 downto 1)) = 0 then
                                    echo_enable <= write_data(0);
                                else
                                    s_axi_bresp <= slave_error;
                                end if;
                            when others => s_axi_bresp <= slave_error;
                        end case;
                    end if;
                end if;
            end if;
        end if;
    end process;

    process (s_axi_aclk)
    begin
        if rising_edge(s_axi_aclk) then
            if s_axi_aresetn = '0' then
                read_pending <= '0';
                s_axi_rresp <= okay;
                s_axi_rdata <= (others => '0');
                snapshot_r <= (others => '0');
            elsif read_pending = '1' then
                if s_axi_rready = '1' then read_pending <= '0'; end if;
            elsif s_axi_arvalid = '1' then
                read_pending <= '1';
                s_axi_rresp <= okay;
                s_axi_rdata <= (others => '0');
                case to_integer(unsigned(s_axi_araddr)) is
                    when reg_id => s_axi_rdata <= mixer_id;
                    when reg_fifo_level =>
                        s_axi_rdata(31) <= playing;
                        s_axi_rdata(15 downto 0) <= std_logic_vector(to_unsigned(level, 16));
                    when reg_underruns => s_axi_rdata <= std_logic_vector(underruns);
                    when reg_overflows => s_axi_rdata <= std_logic_vector(overflows);
                    when reg_line_control => s_axi_rdata(11 downto 0) <= line_control;
                    when reg_udp_control => s_axi_rdata(11 downto 0) <= udp_control;
                    when reg_oled => s_axi_rdata(oled'range) <= oled;
                    -- Save the matching right sample for the next register read.
                    when reg_line_left =>
                        s_axi_rdata <= std_logic_vector(resize(captured_l, 32));
                        snapshot_r <= captured_r;
                    when reg_line_right => s_axi_rdata <= std_logic_vector(resize(snapshot_r, 32));
                    when reg_sample_count => s_axi_rdata <= std_logic_vector(count);
                    when reg_echo_control => s_axi_rdata(0) <= echo_enable;
                    when others => s_axi_rresp <= slave_error;
                end case;
            end if;
        end if;
    end process;
end architecture;
