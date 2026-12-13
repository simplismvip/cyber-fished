#!/usr/bin/env python3
"""Geometric assertions for fished carrier constants."""
import importlib.util
from pathlib import Path

p = Path(__file__).with_name("gen_board.py")
spec = importlib.util.spec_from_file_location("gen_board", p)
g = importlib.util.module_from_spec(spec)
spec.loader.exec_module(g)

EPS = 0.05

def near(a, b):
    assert abs(a - b) <= EPS, f"{a} != {b}"

def main():
    near(g.X1 - g.X0, 50.0)
    near(g.Y1 - g.Y0, 50.0)
    near((g.TFT_X0 + g.TFT_X1) / 2, (g.X0 + g.X1) / 2)
    near((g.TFT_Y0 + g.TFT_Y1) / 2, (g.Y0 + g.Y1) / 2)
    near(g.ESP_ROW_R - g.ESP_ROW_L, 15.24)
    near(g.MIC_ROW_B - g.MIC_ROW_A, 7.62)
    near(abs(g.ESP_PIN1_Y - g.ESP_PIN8_Y), 7 * 2.54)
    near(g.ESP_Y0, 0.0)
    near(g.BOOT_XY[0] - 2.25, 25.0)
    near(g.TFT_W, 43.72)
    near(g.TFT_H, 32.00)
    assert g.TFT_X0 >= 1.0 and g.TFT_Y0 >= 1.0
    assert g.TFT_X1 <= 49.0 and g.TFT_Y1 <= 42.0
    print("check_layout: OK")

if __name__ == "__main__":
    main()