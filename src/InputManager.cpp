#include "InputManager.h"
#include <algorithm>

namespace {
constexpr float kStickDeadzone = 0.5f;

bool anyPressed(std::initializer_list<int> keys) {
    for (int k : keys)
        if (IsKeyPressed(k)) return true;
    return false;
}
bool anyDown(std::initializer_list<int> keys) {
    for (int k : keys)
        if (IsKeyDown(k)) return true;
    return false;
}
bool padPressed(int pad, int button) { return pad >= 0 && IsGamepadAvailable(pad) && IsGamepadButtonPressed(pad, button); }
bool padDown(int pad, int button) { return pad >= 0 && IsGamepadAvailable(pad) && IsGamepadButtonDown(pad, button); }
}  // namespace

void InputManager::update() {
    actionsEnabled_ = true;
    float sw = static_cast<float>(std::max(1, GetScreenWidth()));
    float sh = static_cast<float>(std::max(1, GetScreenHeight()));
    scale_ = std::min(sw / kVirtualWidth, sh / kVirtualHeight);
    offset_ = Vector2{(sw - kVirtualWidth * scale_) * 0.5f, (sh - kVirtualHeight * scale_) * 0.5f};

    Vector2 m = GetMousePosition();
    lastMouse_ = mouse_;
    mouse_ = Vector2{(m.x - offset_.x) / scale_, (m.y - offset_.y) / scale_};
    mouseMoved_ = (mouse_.x != lastMouse_.x || mouse_.y != lastMouse_.y);

    for (int i = 0; i < 2; ++i) {
        prevStick_[i] = curStick_[i];
        curStick_[i] = stick(i);
    }
}

InputManager::StickDirs InputManager::stick(int g) const {
    StickDirs d;
    if (g < 0 || !IsGamepadAvailable(g)) return d;
    float x = GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_X);
    float y = GetGamepadAxisMovement(g, GAMEPAD_AXIS_LEFT_Y);
    d.left = x < -kStickDeadzone || IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_LEFT);
    d.right = x > kStickDeadzone || IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_RIGHT);
    d.up = y < -kStickDeadzone || IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_UP);
    d.down = y > kStickDeadzone || IsGamepadButtonDown(g, GAMEPAD_BUTTON_LEFT_FACE_DOWN);
    return d;
}

bool InputManager::gamepadConnected(int i) const { return i >= 0 && IsGamepadAvailable(i); }

bool InputManager::clicked() const { return actionsEnabled_ && IsMouseButtonPressed(MOUSE_BUTTON_LEFT); }

bool InputManager::hover(Rectangle r) const { return CheckCollisionPointRec(mouse_, r); }

bool InputManager::pressed(int key) const { return actionsEnabled_ && IsKeyPressed(key); }
bool InputManager::down(int key) const { return actionsEnabled_ && IsKeyDown(key); }

// ------------------------------------------------------------------ menu navigation
bool InputManager::confirm() const {
    if (!actionsEnabled_) return false;
    return anyPressed({KEY_ENTER, KEY_KP_ENTER, KEY_SPACE}) || padPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_DOWN) ||
           padPressed(1, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
}
bool InputManager::back() const {
    if (!actionsEnabled_) return false;
    return anyPressed({KEY_ESCAPE, KEY_BACKSPACE}) || padPressed(0, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT) ||
           padPressed(1, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
}
bool InputManager::navUp() const {
    if (!actionsEnabled_) return false;
    return anyPressed({KEY_UP, KEY_W}) || (curStick_[0].up && !prevStick_[0].up) ||
           (curStick_[1].up && !prevStick_[1].up);
}
bool InputManager::navDown() const {
    if (!actionsEnabled_) return false;
    return anyPressed({KEY_DOWN, KEY_S}) || (curStick_[0].down && !prevStick_[0].down) ||
           (curStick_[1].down && !prevStick_[1].down);
}
bool InputManager::navLeft() const {
    if (!actionsEnabled_) return false;
    return anyPressed({KEY_LEFT, KEY_A}) || (curStick_[0].left && !prevStick_[0].left) ||
           (curStick_[1].left && !prevStick_[1].left);
}
bool InputManager::navRight() const {
    if (!actionsEnabled_) return false;
    return anyPressed({KEY_RIGHT, KEY_D}) || (curStick_[0].right && !prevStick_[0].right) ||
           (curStick_[1].right && !prevStick_[1].right);
}
bool InputManager::pausePressed() const {
    if (!actionsEnabled_) return false;
    return IsKeyPressed(KEY_ESCAPE) || padPressed(0, GAMEPAD_BUTTON_MIDDLE_RIGHT) ||
           padPressed(1, GAMEPAD_BUTTON_MIDDLE_RIGHT);
}

// ------------------------------------------------------------------ fight controls
PadState InputManager::pad(KeyLayout layout, int g) const {
    PadState p;
    if (layout != KeyLayout::None) {
        auto keyDown = [&](PadAction act) {
            int k = boundKey(layout, act), k2 = secondaryKey(layout, act);
            return (k > 0 && IsKeyDown(k)) || (k2 > 0 && IsKeyDown(k2));
        };
        auto keyPressed = [&](PadAction act) {
            int k = boundKey(layout, act), k2 = secondaryKey(layout, act);
            return (k > 0 && IsKeyPressed(k)) || (k2 > 0 && IsKeyPressed(k2));
        };
        p.left = keyDown(PadAction::Left);
        p.right = keyDown(PadAction::Right);
        p.up = keyDown(PadAction::Up);
        p.down = keyDown(PadAction::Down);
        p.upPressed = keyPressed(PadAction::Up);
        p.downPressed = keyPressed(PadAction::Down);
        p.punch = keyPressed(PadAction::Punch);
        p.kick = keyPressed(PadAction::Kick);
        p.grapple = keyPressed(PadAction::Grapple);
        p.special = keyPressed(PadAction::Special);
        p.guard = keyDown(PadAction::Guard);
        p.dash = keyDown(PadAction::Dash);
        p.grappleHeld = keyDown(PadAction::Grapple);
    }
    if (g >= 0 && g < 2 && IsGamepadAvailable(g)) {
        const StickDirs& s = curStick_[g];
        const StickDirs& ps = prevStick_[g];
        p.left |= s.left;
        p.right |= s.right;
        p.up |= s.up;
        p.down |= s.down;
        p.upPressed |= s.up && !ps.up;
        p.downPressed |= s.down && !ps.down;
        p.punch |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_LEFT);    // X / Square
        p.kick |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);     // A / Cross
        p.grapple |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT); // B / Circle
        p.grappleHeld |= padDown(g, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
        p.special |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_UP);    // Y / Triangle
        p.guard |= padDown(g, GAMEPAD_BUTTON_RIGHT_TRIGGER_1) || padDown(g, GAMEPAD_BUTTON_RIGHT_TRIGGER_2) ||
                   GetGamepadAxisMovement(g, GAMEPAD_AXIS_RIGHT_TRIGGER) > 0.3f;
        p.dash |= padDown(g, GAMEPAD_BUTTON_LEFT_TRIGGER_1) || padDown(g, GAMEPAD_BUTTON_LEFT_TRIGGER_2);
    }
    return p;
}

PadState InputManager::proAdvancedPad() const {
    // PRO keyboard, advanced ruleset: W/A/S/D directions, E hold = grapple (context), R = grapple press,
    // Q = stance switch, F hold + technique key = feint, Space = guard, any punch key = punch.
    PadState p;
    p.left = IsKeyDown(KEY_A); p.right = IsKeyDown(KEY_D);
    p.up = IsKeyDown(KEY_W); p.down = IsKeyDown(KEY_S);
    p.guard = IsKeyDown(KEY_SPACE);
    p.grappleHeld = IsKeyDown(KEY_E);
    p.grapple = IsKeyPressed(KEY_R);
    p.stanceSwitch = IsKeyPressed(KEY_Q);
    p.feintModifier = IsKeyDown(KEY_F);
    p.punch = IsKeyPressed(KEY_J) || IsKeyPressed(KEY_K) || IsKeyPressed(KEY_L) || IsKeyPressed(KEY_U) || IsKeyPressed(KEY_H);
    p.kick = IsKeyPressed(KEY_N) || IsKeyPressed(KEY_B) || IsKeyPressed(KEY_M);
    return p;
}

FighterCommand InputManager::proCommand() const {
    FighterCommand c;
    if (IsKeyDown(KEY_A)) c.moveDir -= 1.0f;
    if (IsKeyDown(KEY_D)) c.moveDir += 1.0f;
    c.fastStep = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
    c.guard = IsKeyDown(KEY_SPACE);
    c.slip = IsKeyPressed(KEY_W);
    c.duck = IsKeyPressed(KEY_S);
    c.special = IsKeyPressed(KEY_O);

    struct Bind { int key; AttackType type; };
    static const Bind binds[] = {
        {KEY_J, AttackType::Jab},       {KEY_K, AttackType::Cross},
        {KEY_L, AttackType::Hook},      {KEY_U, AttackType::Uppercut},
        {KEY_H, AttackType::BodyPunch}, {KEY_N, AttackType::LowKick},
        {KEY_B, AttackType::MiddleKick},{KEY_M, AttackType::HighKick},
        {KEY_T, AttackType::Takedown},  {KEY_G, AttackType::Clinch},
    };
    for (const Bind& b : binds) {
        if (IsKeyPressed(b.key)) {
            c.hasAttack = true;
            c.attack = b.type;
            break;
        }
    }
    return c;
}

// ------------------------------------------------------------------ key bindings
int InputManager::defaultKey(KeyLayout layout, PadAction a) {
    static const int solo[] = {KEY_A, KEY_D, KEY_W, KEY_S, KEY_J, KEY_K, KEY_L, KEY_O, KEY_SPACE, KEY_LEFT_SHIFT};
    static const int p1[] = {KEY_A, KEY_D, KEY_W, KEY_S, KEY_F, KEY_G, KEY_H, KEY_T, KEY_SPACE, KEY_LEFT_SHIFT};
    static const int p2[] = {KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_COMMA, KEY_PERIOD, KEY_SLASH, KEY_SEMICOLON,
                             KEY_RIGHT_SHIFT, KEY_RIGHT_CONTROL};
    const int i = static_cast<int>(a);
    if (i < 0 || i >= static_cast<int>(PadAction::Count)) return 0;
    switch (layout) {
        case KeyLayout::Solo: return solo[i];
        case KeyLayout::VersusP1: return p1[i];
        case KeyLayout::VersusP2: return p2[i];
        case KeyLayout::None: break;
    }
    return 0;
}

int InputManager::secondaryKey(KeyLayout layout, PadAction a) {
    if (layout == KeyLayout::Solo) {
        switch (a) {
            case PadAction::Left: return KEY_LEFT;
            case PadAction::Right: return KEY_RIGHT;
            case PadAction::Up: return KEY_UP;
            case PadAction::Down: return KEY_DOWN;
            case PadAction::Dash: return KEY_RIGHT_SHIFT;
            default: return 0;
        }
    }
    if (layout == KeyLayout::VersusP2) {
        switch (a) {
            case PadAction::Punch: return KEY_KP_1;
            case PadAction::Kick: return KEY_KP_2;
            case PadAction::Grapple: return KEY_KP_3;
            case PadAction::Special: return KEY_KP_4;
            case PadAction::Guard: return KEY_KP_0;
            case PadAction::Dash: return KEY_KP_ENTER;
            default: return 0;
        }
    }
    return 0;
}

std::string InputManager::bindingName(KeyLayout layout, PadAction a) {
    static const char* names[] = {"left", "right", "up", "down", "punch", "kick", "grab", "special", "guard", "dash"};
    const char* prefix = layout == KeyLayout::Solo ? "solo" : layout == KeyLayout::VersusP1 ? "p1" : "p2";
    int i = static_cast<int>(a);
    return std::string(prefix) + "." + (i >= 0 && i < 10 ? names[i] : "?");
}

const char* InputManager::actionLabel(PadAction a) {
    static const char* labels[] = {"LEFT", "RIGHT", "UP / SLIP", "DOWN / DUCK", "PUNCH", "KICK", "GRAB", "SPECIAL",
                                   "GUARD", "DASH"};
    int i = static_cast<int>(a);
    return i >= 0 && i < 10 ? labels[i] : "?";
}

int InputManager::boundKey(KeyLayout layout, PadAction a) const {
    if (bindings_) {
        auto it = bindings_->find(bindingName(layout, a));
        if (it != bindings_->end() && isBindable(it->second)) return it->second;
    }
    return defaultKey(layout, a);
}

bool InputManager::isBindable(int key) {
    if (key <= 0 || key > 400) return false;
    return key != KEY_ESCAPE && key != KEY_F2 && key != KEY_F11 && key != KEY_ENTER && key != KEY_BACKSPACE;
}

std::string InputManager::keyName(int key) {
    if (key >= KEY_A && key <= KEY_Z) return std::string(1, static_cast<char>('A' + (key - KEY_A)));
    if (key >= KEY_ZERO && key <= KEY_NINE) return std::string(1, static_cast<char>('0' + (key - KEY_ZERO)));
    if (key >= KEY_KP_0 && key <= KEY_KP_9) return "NUM" + std::to_string(key - KEY_KP_0);
    if (key >= KEY_F1 && key <= KEY_F12) return "F" + std::to_string(key - KEY_F1 + 1);
    switch (key) {
        case KEY_SPACE: return "SPACE";
        case KEY_LEFT_SHIFT: return "L-SHIFT";
        case KEY_RIGHT_SHIFT: return "R-SHIFT";
        case KEY_LEFT_CONTROL: return "L-CTRL";
        case KEY_RIGHT_CONTROL: return "R-CTRL";
        case KEY_LEFT_ALT: return "L-ALT";
        case KEY_RIGHT_ALT: return "R-ALT";
        case KEY_LEFT: return "LEFT";
        case KEY_RIGHT: return "RIGHT";
        case KEY_UP: return "UP";
        case KEY_DOWN: return "DOWN";
        case KEY_TAB: return "TAB";
        case KEY_CAPS_LOCK: return "CAPS";
        case KEY_COMMA: return ",";
        case KEY_PERIOD: return ".";
        case KEY_SLASH: return "/";
        case KEY_SEMICOLON: return ";";
        case KEY_APOSTROPHE: return "'";
        case KEY_LEFT_BRACKET: return "[";
        case KEY_RIGHT_BRACKET: return "]";
        case KEY_BACKSLASH: return "\\";
        case KEY_MINUS: return "-";
        case KEY_EQUAL: return "=";
        case KEY_GRAVE: return "`";
        case KEY_INSERT: return "INS";
        case KEY_DELETE: return "DEL";
        case KEY_HOME: return "HOME";
        case KEY_END: return "END";
        case KEY_PAGE_UP: return "PG UP";
        case KEY_PAGE_DOWN: return "PG DN";
        case KEY_KP_ENTER: return "NUM ENTER";
        case KEY_KP_DECIMAL: return "NUM .";
        case KEY_KP_ADD: return "NUM +";
        case KEY_KP_SUBTRACT: return "NUM -";
        case KEY_KP_MULTIPLY: return "NUM *";
        case KEY_KP_DIVIDE: return "NUM /";
        default: break;
    }
    return "KEY " + std::to_string(key);
}
