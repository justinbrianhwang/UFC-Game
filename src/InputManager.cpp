#include "InputManager.h"
#include <algorithm>

void InputManager::update() {
    float sw = static_cast<float>(std::max(1, GetScreenWidth()));
    float sh = static_cast<float>(std::max(1, GetScreenHeight()));
    scale_ = std::min(sw / kVirtualWidth, sh / kVirtualHeight);
    offset_ = Vector2{(sw - kVirtualWidth * scale_) * 0.5f, (sh - kVirtualHeight * scale_) * 0.5f};

    Vector2 m = GetMousePosition();
    lastMouse_ = mouse_;
    mouse_ = Vector2{(m.x - offset_.x) / scale_, (m.y - offset_.y) / scale_};
    mouseMoved_ = (mouse_.x != lastMouse_.x || mouse_.y != lastMouse_.y);
}

bool InputManager::clicked() const { return IsMouseButtonPressed(MOUSE_BUTTON_LEFT); }

bool InputManager::hover(Rectangle r) const { return CheckCollisionPointRec(mouse_, r); }

bool InputManager::pressed(int key) const { return IsKeyPressed(key); }
bool InputManager::down(int key) const { return IsKeyDown(key); }

bool InputManager::confirm() const {
    return IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) || IsKeyPressed(KEY_SPACE);
}

bool InputManager::back() const { return IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_BACKSPACE); }

FighterCommand InputManager::fighterCommand() const {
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
