-- What a design written in VHDL commonly holds: a memory written and read at the clock, a table, an entity instantiated
-- twice with a generic, a state machine reset without a clock, a signed comparison. vhdl_twin.v says the same in
-- Verilog, and gives the reference trace this netlist replays (#299).
--
-- Made with GHDL and Yosys, in a directory where vhdl_twin.v is not the Verilog twin, which this would overwrite:
--   ghdl synth --std=08 --out=verilog vhdl_twin.vhd -e vhdl_twin > vhdl_twin.v
--   yosys -q -p "read_verilog vhdl_twin.v; rename -hide */w:n[0123456789]*; hierarchy -check -top vhdl_twin; proc; opt; memory -nomap; opt; write_json vhdl_twin.ghdl.json"
-- and with the Yosys plugin of GHDL (OSS CAD Suite for Linux; the one for Windows has none):
--   yosys -m ghdl -q -p "ghdl --std=08 vhdl_twin.vhd -e vhdl_twin; hierarchy -check -top vhdl_twin; proc; opt; memory -nomap; opt; write_json vhdl_twin.plugin.json"
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity stage is
    generic (STEP : natural := 1);
    port (
        clk    : in  std_logic;
        enable : in  std_logic;
        value  : out unsigned(7 downto 0)
    );
end entity;

architecture rtl of stage is
    signal count : unsigned(7 downto 0) := (others => '0');
begin
    process (clk)
    begin
        if rising_edge(clk) then
            if enable = '1' then
                count <= count + STEP;
            end if;
        end if;
    end process;
    value <= count;
end architecture;

library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity vhdl_twin is
    port (
        clk   : in  std_logic;
        reset : in  std_logic;
        we    : in  std_logic;
        addr  : in  unsigned(3 downto 0);
        din   : in  std_logic_vector(7 downto 0);
        dout  : out std_logic_vector(7 downto 0);
        rom   : out std_logic_vector(7 downto 0);
        sum   : out unsigned(7 downto 0);
        state : out std_logic_vector(1 downto 0);
        less  : out std_logic
    );
end entity;

architecture rtl of vhdl_twin is
    type ram_t is array (0 to 15) of std_logic_vector(7 downto 0);
    signal ram : ram_t := (others => (others => '0'));
    type rom_t is array (0 to 7) of std_logic_vector(7 downto 0);
    constant words : rom_t := (x"48", x"65", x"6c", x"6c", x"6f", x"2c", x"20", x"21");
    type state_t is (idle, load, run, done);
    signal current : state_t := idle;
    signal a, b    : unsigned(7 downto 0);
    signal dout_r  : std_logic_vector(7 downto 0) := (others => '0');
    signal rom_r   : std_logic_vector(7 downto 0) := (others => '0');
begin
    first  : entity work.stage generic map (STEP => 1) port map (clk => clk, enable => '1', value => a);
    second : entity work.stage generic map (STEP => 3) port map (clk => clk, enable => we, value => b);
    sum  <= a + b;
    less <= '1' when signed(din) < to_signed(-3, 8) else '0';

    -- The read sees the word as it was before a write at the same edge.
    process (clk)
    begin
        if rising_edge(clk) then
            if we = '1' then
                ram(to_integer(addr)) <= din;
            end if;
            dout_r <= ram(to_integer(addr));
            rom_r  <= words(to_integer(addr(2 downto 0)));
        end if;
    end process;
    dout <= dout_r;
    rom  <= rom_r;

    process (clk, reset)
    begin
        if reset = '1' then
            current <= idle;
        elsif rising_edge(clk) then
            case current is
                when idle => if we = '1' then current <= load; end if;
                when load => current <= run;
                when run  => if addr = 15 then current <= done; end if;
                when done => current <= idle;
            end case;
        end if;
    end process;
    with current select state <= "00" when idle, "01" when load, "10" when run, "11" when done;
end architecture;
