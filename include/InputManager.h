#pragma once
#include "SimpleControls.h"
#include "Types.h"
#include "raylib.h"
#include <map>
#include <string>

// Which physical keys feed a player's PadState.
enum class KeyLayout {
    Solo,       // single player: A/D W/S (or arrows), J punch, K kick, L grapple, O special, Space guard, Shift dash
    VersusP1,   // left half:  W/A/S/D, F punch, G kick, H grapple, T special, Space guard, Left Shift dash
    None,       // gamepad only
    VersusP2,   // right half: arrows, , . / ; (or numpad 1 2 3 4), Right Shift / Num0 guard, Right Ctrl / Num Enter dash
};

// The ten actions of the SIMPLE scheme; each can be rebound per layout (Settings -> Key bindings).
enum class PadAction { Left, Right, Up, Down, Punch, Kick, Grapple, Special, Guard, Dash, Count };

// Keyboard + mouse + gamepads. Converts the real mouse position into virtual 1920x1080
// coordinates, turns keys/buttons into PadStates (Simple scheme) or FighterCommands (Pro scheme)
// and offers menu navigation that works with keyboard and gamepad alike.
class InputManager {
public:
    void update();                                   // once per frame, before screens update
    void discardActions() { actionsEnabled_ = false; } // suppress remaining UI input until next frame

    Vector2 mouse() const { return mouse_; }
    bool mouseMoved() const { return actionsEnabled_ && mouseMoved_; }
    bool clicked() const;                            // left button pressed this frame
    bool hover(Rectangle r) const;

    bool pressed(int key) const;
    bool down(int key) const;

    // ---- menu navigation (keyboard: arrows / WASD, Enter / Space, Esc / Backspace; gamepad: d-pad / stick, A, B)
    bool confirm() const;
    bool back() const;
    bool navUp() const;
    bool navDown() const;
    bool navLeft() const;
    bool navRight() const;
    bool pausePressed() const;                       // Esc or gamepad Start

    // ---- fight controls
    // Simple scheme: keys of `layout`, merged with gamepad `gamepad` (-1 = none).
    PadState pad(KeyLayout layout, int gamepad) const;
    FighterCommand proCommand() const;               // Pro scheme (one key per technique, keyboard only)
    PadState proAdvancedPad() const;                 // Pro scheme, advanced-ruleset keys (E, R, Q, F)
    FighterCommand fighterCommand() const { return proCommand(); }
    bool gamepadConnected(int i) const;

    // ---- key bindings (Solo / VersusP1 / VersusP2). Overrides live in the player profile
    // (PlayerProfile::keyBindings, "solo.punch" -> key code); missing entries use the defaults.
    // Fixed secondary keys stay active (arrows for Solo, numpad for P2, Right Shift dash for Solo).
    void setBindings(const std::map<std::string, int>* overrides) { bindings_ = overrides; }
    int boundKey(KeyLayout layout, PadAction a) const;
    static int defaultKey(KeyLayout layout, PadAction a);
    static int secondaryKey(KeyLayout layout, PadAction a);   // 0 = none
    static std::string bindingName(KeyLayout layout, PadAction a);   // "solo.punch"
    static const char* actionLabel(PadAction a);                     // "PUNCH"
    static std::string keyName(int key);                             // "J", "SPACE", "L-SHIFT", "NUM1"
    std::string keyLabel(KeyLayout layout, PadAction a) const { return keyName(boundKey(layout, a)); }
    static bool isBindable(int key);                                 // not Esc / F2 / F11 / Enter

    // Mapping from window pixels to the virtual canvas (letterboxed).
    float scale() const { return scale_; }
    Vector2 offset() const { return offset_; }

private:
    bool actionsEnabled_ = true;
    struct StickDirs { bool up = false, down = false, left = false, right = false; };
    StickDirs stick(int gamepad) const;               // left stick + d-pad, current frame

    Vector2 mouse_{0, 0};
    Vector2 lastMouse_{0, 0};
    bool mouseMoved_ = false;
    float scale_ = 1.0f;
    Vector2 offset_{0, 0};
    const std::map<std::string, int>* bindings_ = nullptr;
    StickDirs prevStick_[2]{};                        // previous frame, for edge detection
    StickDirs curStick_[2]{};
};
