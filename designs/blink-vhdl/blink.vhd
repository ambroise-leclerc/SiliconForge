-- A LED that blinks, as on a Sipeed Tang Nano 4K: its 27 MHz clock divided by a 24-bit counter, whose top bit is the
-- LED (a period of 0.62 s). The key held down holds the counter at zero. The VHDL twin of designs/blink/blink.v.
library ieee;
use ieee.std_logic_1164.all;
use ieee.numeric_std.all;

entity blink is
    port (
        clk : in  std_logic;
        key : in  std_logic;
        led : out std_logic
    );
end entity;

architecture rtl of blink is
    signal counter : unsigned(23 downto 0) := (others => '0');
begin
    process (clk)
    begin
        if rising_edge(clk) then
            if key = '0' then
                counter <= (others => '0');
            else
                counter <= counter + 1;
            end if;
        end if;
    end process;
    led <= counter(23);
end architecture;
