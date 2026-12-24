#!/usr/bin/env python3
import argparse
from PIL import Image, ImageDraw, ImageFont

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", required=True)
    args = parser.parse_args()
    image = Image.new("RGB", (144, 80), (220, 35, 45))
    draw = ImageDraw.Draw(image)
    # High-contrast PSP icon: play mark and compact product wordmark.
    draw.rounded_rectangle((8, 8, 136, 72), radius=10, fill=(190, 22, 34))
    draw.polygon([(25, 22), (25, 58), (55, 40)], fill=(255, 255, 255))
    font = ImageFont.load_default()
    draw.text((63, 31), "Rutube", font=font, fill=(255, 255, 255))
    draw.text((63, 44), "Mini", font=font, fill=(255, 235, 235))
    image.save(args.output, format="PNG", optimize=True)

if __name__ == "__main__":
    main()
