#pragma once
#include "Types.h"
#include "raylib.h"

// Keyboard + mouse. Converts the real mouse position into virtual 1920x1080 coordinates and
// turns the fight keys (spec section 08) into a FighterCommand.
class InputManager {
public:
    void update();                                   // once per frame, before screens update

    Vector2 mouse() const { return mouse_; }
    bool mouseMoved() const { return mouseMoved_; }
    bool clicked() const;                            // left button pressed this frame
    bool hover(Rectangle r) const;

    bool pressed(int key) const;
    bool down(int key) const;
    bool confirm() const;                            // Enter / Space
    bool back() const;                               // Esc / Backspace

    FighterCommand fighterCommand() const;           // player 1 fight controls

    // Mapping from window pixels to the virtual canvas (letterboxed).
    float scale() const { return scale_; }
    Vector2 offset() const { return offset_; }

private:
    Vector2 mouse_{0, 0};
    Vector2 lastMouse_{0, 0};
    bool mouseMoved_ = false;
    float scale_ = 1.0f;
    Vector2 offset_{0, 0};
};
