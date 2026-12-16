# Avnet ZedBoard master XDC Rev C/D: on-board OLED (bank 13) and LD0 (bank 33).
set_property -dict {PACKAGE_PIN U10 IOSTANDARD LVCMOS33} [get_ports OLED_DC]
set_property -dict {PACKAGE_PIN U9 IOSTANDARD LVCMOS33} [get_ports OLED_RES]
set_property -dict {PACKAGE_PIN AB12 IOSTANDARD LVCMOS33} [get_ports OLED_SCLK]
set_property -dict {PACKAGE_PIN AA12 IOSTANDARD LVCMOS33} [get_ports OLED_SDIN]
set_property -dict {PACKAGE_PIN U11 IOSTANDARD LVCMOS33} [get_ports OLED_VBAT]
set_property -dict {PACKAGE_PIN U12 IOSTANDARD LVCMOS33} [get_ports OLED_VDD]
set_property -dict {PACKAGE_PIN T22 IOSTANDARD LVCMOS33} [get_ports LD0]
