#pragma once

// ESP32-C3 SuperMini + 1.54 寸 ST7789 240x240
//
// 屏幕（背光直接接 3.3V，不占 GPIO）
//   SCK  GPIO4
//   MOSI GPIO6
//   CS   GPIO7
//   DC   GPIO10
//   RST  GPIO3
// 板载按键
//   BOOT GPIO9   短按喂食，长按切换场景。RST 是硬件复位，软件不能改用途。
// 温湿度 AHT20
//   SDA  GPIO20
//   SCL  GPIO21
// 板载 LED：GPIO8（兼启动配置脚；应用里晚一点再改成输出即可）
#define BOARD_LED_GPIO 8
#define BOARD_LED_ACTIVE_LEVEL 0  // SuperMini 常见低电平点亮

#define BOARD_LCD_SCK 4
#define BOARD_LCD_MOSI 6
#define BOARD_LCD_CS 7
#define BOARD_LCD_DC 10
#define BOARD_LCD_RST 3
#define BOARD_LCD_PCLK_HZ (40 * 1000 * 1000)

#define BOARD_LCD_WIDTH 240
#define BOARD_LCD_HEIGHT 240

// 花屏、颜色不对时只改下面几项，重新编译即可。
#define BOARD_LCD_LITTLE_ENDIAN 1  // 改 0：软件交换 RGB565 字节序
#define BOARD_LCD_INVERT 1         // 改 0：颜色反相
#define BOARD_LCD_BGR 0            // 改 1：红蓝对调
// 屏上放棱镜观看，反射会左右颠倒。这里预先镜像，透过棱镜才是正的。
#define BOARD_LCD_MIRROR_X 1
#define BOARD_LCD_MIRROR_Y 0
// 模组在板上转了 90° 只是安装位置，不改变观看时的画面方向。
#define BOARD_LCD_SWAP_XY 0
// 棱镜转到最亮的一面时，画面会躺下。送屏前逆时针转 90°，这一面看起来就是正的。
#define BOARD_LCD_ROTATE_CCW 1
#define BOARD_LCD_X_GAP 0
#define BOARD_LCD_Y_GAP 0

#define BOARD_BOOT_GPIO 9
#define BOARD_I2C_SDA 20
#define BOARD_I2C_SCL 21
#define BOARD_I2C_HZ 100000

#define BOARD_BOOT_LONG_US 800000

// INMP441（转接板可空贴）。律动条读取 I2S，数据线持续为 0 就当没焊。
#define BOARD_MIC_SCK_GPIO 0
#define BOARD_MIC_WS_GPIO 1
#define BOARD_MIC_SD_GPIO 5
