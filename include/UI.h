#pragma once
#include "raylib.h"
#include <string>

class Game;

// Broadcast-style UI kit shared by all screens (black / UFC red / white, slanted panels).
namespace ui {

// Palette
inline const Color kRed{210, 10, 10, 255};
inline const Color kRedDark{120, 6, 8, 255};
inline const Color kBlack{10, 10, 12, 255};
inline const Color kPanel{18, 18, 22, 235};
inline const Color kPanelLight{34, 34, 40, 240};
inline const Color kWhite{245, 245, 245, 255};
inline const Color kGray{140, 140, 150, 255};
inline const Color kDim{80, 80, 90, 255};
inline const Color kGold{212, 175, 55, 255};
inline const Color kBlue{30, 110, 220, 255};
inline const Color kGreen{60, 200, 90, 255};
inline const Color kStamina{240, 190, 30, 255};

enum class Align { Left, Center, Right };

void init(Game& game);   // binds fonts

// Text
void text(const std::string& s, float x, float y, float size, Color c, Align a = Align::Left,
          bool title = false, float spacing = 1.0f);
void textShadow(const std::string& s, float x, float y, float size, Color c, Align a = Align::Left,
                bool title = true);
Vector2 measure(const std::string& s, float size, bool title = false, float spacing = 1.0f);

// Shapes
// Parallelogram slanted by `slant` px (top edge shifted right).
void slantRect(float x, float y, float w, float h, float slant, Color c);
void slantRectLines(float x, float y, float w, float h, float slant, float thick, Color c);
void gradientV(float x, float y, float w, float h, Color top, Color bottom);
void vignette(float strength);
void scanlines(float alpha);

// Widgets
// Menu button with hover/selected states. Returns true when clicked (mouse) this frame.
bool menuButton(Game& game, Rectangle r, const std::string& label, bool selected,
                const std::string& sub = "");
// Horizontal gauge, optionally drawn right-to-left (for the P2 side of the HUD).
void gauge(Rectangle r, float value01, float ghost01, Color fill, bool rightToLeft, float slant = 0.0f);
// "Tale of the tape" stat bar 0..100.
void statBar(float x, float y, float w, const std::string& label, int value, Color c);
void keyCap(float x, float y, const std::string& key, float size = 34.0f);

Color fade(Color c, float a);
Color lerpColor(Color a, Color b, float t);

}  // namespace ui
