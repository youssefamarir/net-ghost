#pragma once

typedef struct {
    int lcd_clk, lcd_mosi, lcd_cs, lcd_dc, lcd_rst, lcd_bl;
    int tp_sda, tp_scl, tp_int, tp_rst;
} board_wiring_t;

extern board_wiring_t board_wiring;
void board_detect(void);

#define LCD_CLK   board_wiring.lcd_clk
#define LCD_MOSI  board_wiring.lcd_mosi
#define LCD_MISO  -1
#define LCD_CS    board_wiring.lcd_cs
#define LCD_DC    board_wiring.lcd_dc
#define LCD_RST   board_wiring.lcd_rst
#define LCD_BL    board_wiring.lcd_bl
#define LCD_W     240
#define LCD_H     240
#define LCD_SPI_HZ (40 * 1000 * 1000)

#define TP_SDA    board_wiring.tp_sda
#define TP_SCL    board_wiring.tp_scl
#define TP_INT    board_wiring.tp_int
#define TP_RST    board_wiring.tp_rst
#define TP_ADDR   0x15

#define BME_SDA   1
#define BME_SCL   2

#define ETH_CLK   13
#define ETH_MISO  12
#define ETH_MOSI  11
#define ETH_CS    14
#define ETH_INT   10
#define ETH_RST   9

#define BATT_ADC_GPIO   4
#define BATT_DIVIDER    2.0f
#define BATT_CHG_GPIO   5