#pragma once

#include "driver/gpio.h"
#include "driver/spi_master.h"
#include "esp_io_expander.h"

// Brochage Waveshare ESP32-S3-Touch-LCD-1.46.
#define BOARD_LCD_H_RES 412
#define BOARD_LCD_V_RES 412

#define BOARD_LCD_HOST SPI2_HOST
#define BOARD_LCD_PIN_SCK GPIO_NUM_40
#define BOARD_LCD_PIN_DATA0 GPIO_NUM_46
#define BOARD_LCD_PIN_DATA1 GPIO_NUM_45
#define BOARD_LCD_PIN_DATA2 GPIO_NUM_42
#define BOARD_LCD_PIN_DATA3 GPIO_NUM_41
#define BOARD_LCD_PIN_CS GPIO_NUM_21
#define BOARD_LCD_PIN_BL GPIO_NUM_5

#define BOARD_I2C_PORT I2C_NUM_0
#define BOARD_I2C_PIN_SCL GPIO_NUM_10
#define BOARD_I2C_PIN_SDA GPIO_NUM_11
#define BOARD_TOUCH_PIN_INT GPIO_NUM_4

// Les resets écran et tactile passent par l'expandeur, pas par un GPIO direct.
#define BOARD_TOUCH_RST_EXIO IO_EXPANDER_PIN_NUM_0
#define BOARD_LCD_RST_EXIO IO_EXPANDER_PIN_NUM_1

// GPIO7 maintient l'alimentation quand la carte tourne sur batterie.
#define BOARD_PWR_PIN GPIO_NUM_7
#define BOARD_PWR_KEY_PIN GPIO_NUM_6
#define BOARD_BOOT_PIN GPIO_NUM_0

// La démo Waveshare lit la batterie sur GPIO8, canal ADC1_CH7, via un pont diviseur par 3.
#define BOARD_BAT_ADC_GPIO GPIO_NUM_8

// Micro I2S à droite, haut-parleur PCM5101 à gauche, comme le câblage de la carte.
#define BOARD_AUDIO_SAMPLE_RATE 24000
#define BOARD_MIC_SCK GPIO_NUM_15
#define BOARD_MIC_WS GPIO_NUM_2
#define BOARD_MIC_DIN GPIO_NUM_39
#define BOARD_SPK_BCLK GPIO_NUM_48
#define BOARD_SPK_LRCK GPIO_NUM_38
#define BOARD_SPK_DOUT GPIO_NUM_47
