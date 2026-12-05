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
    switch (layout) {
        case KeyLayout::None: break;
        case KeyLayout::Solo:
            p.left = anyDown({KEY_A, KEY_LEFT});
            p.right = anyDown({KEY_D, KEY_RIGHT});
            p.up = anyDown({KEY_W, KEY_UP});
            p.down = anyDown({KEY_S, KEY_DOWN});
            p.upPressed = anyPressed({KEY_W, KEY_UP});
            p.downPressed = anyPressed({KEY_S, KEY_DOWN});
            p.punch = IsKeyPressed(KEY_J);
            p.kick = IsKeyPressed(KEY_K);
            p.grapple = IsKeyPressed(KEY_L);
            p.special = IsKeyPressed(KEY_O);
            p.guard = IsKeyDown(KEY_SPACE);
            p.dash = anyDown({KEY_LEFT_SHIFT, KEY_RIGHT_SHIFT});
            break;
        case KeyLayout::VersusP1:
            p.left = IsKeyDown(KEY_A);
            p.right = IsKeyDown(KEY_D);
            p.up = IsKeyDown(KEY_W);
            p.down = IsKeyDown(KEY_S);
            p.upPressed = IsKeyPressed(KEY_W);
            p.downPressed = IsKeyPressed(KEY_S);
            p.punch = IsKeyPressed(KEY_F);
            p.kick = IsKeyPressed(KEY_G);
            p.grapple = IsKeyPressed(KEY_H);
            p.special = IsKeyPressed(KEY_T);
            p.guard = IsKeyDown(KEY_SPACE);
            p.dash = IsKeyDown(KEY_LEFT_SHIFT);
            break;
        case KeyLayout::VersusP2:
            p.left = IsKeyDown(KEY_LEFT);
            p.right = IsKeyDown(KEY_RIGHT);
            p.up = IsKeyDown(KEY_UP);
            p.down = IsKeyDown(KEY_DOWN);
            p.upPressed = IsKeyPressed(KEY_UP);
            p.downPressed = IsKeyPressed(KEY_DOWN);
            p.punch = anyPressed({KEY_COMMA, KEY_KP_1});
            p.kick = anyPressed({KEY_PERIOD, KEY_KP_2});
            p.grapple = anyPressed({KEY_SLASH, KEY_KP_3});
            p.special = anyPressed({KEY_SEMICOLON, KEY_KP_4});
            p.guard = anyDown({KEY_RIGHT_SHIFT, KEY_KP_0});
            p.dash = anyDown({KEY_RIGHT_CONTROL, KEY_KP_ENTER});
            break;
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
        p.special |= IsGamepadButtonPressed(g, GAMEPAD_BUTTON_RIGHT_FACE_UP);    // Y / Triangle
        p.guard |= padDown(g, GAMEPAD_BUTTON_RIGHT_TRIGGER_1) || padDown(g, GAMEPAD_BUTTON_RIGHT_TRIGGER_2) ||
                   GetGamepadAxisMovement(g, GAMEPAD_AXIS_RIGHT_TRIGGER) > 0.3f;
        p.dash |= padDown(g, GAMEPAD_BUTTON_LEFT_TRIGGER_1) || padDown(g, GAMEPAD_BUTTON_LEFT_TRIGGER_2);
    }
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
