# Copyright 2026 Adrian Ferguson
# SPDX-License-Identifier: Apache-2.0
"""The film's colours, in one place. They match src/console/web/ui.css."""

PAGE = "#f3f7f6"
PANEL = "#ffffff"
TEXT = "#12302b"
SOFT = "#4a625d"
ACCENT = "#1f9d84"
ACCENT_INK = "#0b6552"   # the accent, dark enough for text on the page colour
AMBER = "#e0a526"
LINE = "#d3e2de"
WASH = "#e7f2ef"
GREY_BAR = "#aebfba"
# The QNX terminal stays black with light text, as a real QNX screen does.
TERMINAL = "#000000"
TERMINAL_TEXT = "#e6f4f8"
TERMINAL_GREEN = "#7ee0c3"

# Every picture is drawn on a 1280 by 720 plan and made at S times that: 1920 by 1080.
S = 1.5


def px(value):
    return round(value * S)


class Scaled:
    """Draw with plan coordinates on the full size picture. Fonts are made at full size by the caller."""

    def __init__(self, draw):
        self.draw = draw

    @staticmethod
    def points(value):
        if isinstance(value, (int, float)):
            return value * S
        scaled = [Scaled.points(item) for item in value]
        return tuple(scaled) if isinstance(value, tuple) else scaled

    @staticmethod
    def stroke(width):
        return max(1, px(width)) if width else 0

    def text(self, xy, text, font=None, fill=None, anchor=None):
        self.draw.text(self.points(xy), text, font=font, fill=fill, anchor=anchor)

    def multiline_text(self, xy, text, fill=None, font=None, spacing=4):
        self.draw.multiline_text(self.points(xy), text, fill=fill, font=font, spacing=spacing * S)

    def rounded_rectangle(self, box, radius=0, fill=None, outline=None, width=1):
        self.draw.rounded_rectangle(self.points(box), radius * S, fill, outline, self.stroke(width))

    def ellipse(self, box, fill=None, outline=None, width=1):
        self.draw.ellipse(self.points(box), fill, outline, self.stroke(width))

    def line(self, xy, fill=None, width=0):
        self.draw.line(self.points(xy), fill, self.stroke(width))
