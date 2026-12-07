#pragma once
#include "AttackData.h"
#include "Types.h"
#include <deque>
#include <memory>
#include <string>

struct FighterStats {
    int power = 80, speed = 80, stamina = 80, defense = 80, grappling = 80;
};

// Which AI strategy (Strategy Pattern) a fighter uses when controlled by the computer.
enum class FightStyle {
    PressureBoxer, CounterStriker, PocketBoxer, AllRounder,
    VolumeStriker, PowerStriker, Grappler, Wrestler
};

// Appearance data for the procedural 2D character renderer (used when no PNG sprites exist).
struct FighterLook {
    RGBA skin{224, 172, 135, 255};
    RGBA hair{40, 28, 20, 255};
    RGBA trunks{180, 20, 30, 255};
    RGBA trunksTrim{255, 255, 255, 255};
    RGBA gloves{20, 20, 20, 255};
    int hairStyle = 0;      // 0 buzz, 1 short, 2 slick-back, 3 bald, 4 curly top
    int beard = 0;          // 0 none, 1 stubble, 2 full beard
    bool tattoos = false;
    float bulk = 1.0f;      // 0.9 lean .. 1.15 stocky
};

// Static roster information (what the select screen shows). Owned by value by Fighter.
struct FighterProfile {
    std::string id;          // folder key: assets/portraits/<id>.png, assets/fighters/<id>/
    std::string name;        // "Ilia Topuria"
    std::string shortName;   // "Topuria"
    std::string nickname;    // "El Matador"
    std::string styleName;   // "Pressure Boxer"
    std::string styleDesc;   // "Close-range boxing, pressure, combinations"
    std::string specialName;
    std::string specialDesc;
    std::string country;
    FighterStats stats;
    FightStyle style = FightStyle::AllRounder;
    FighterLook look;
    Stance stance = Stance::Orthodox;   // preferred stance (advanced rules only)
};

// Abstract base class for every fighter (spec section 16).
// Encapsulation: health/stamina/body-part damage are private and only change through
// takeDamage()/spendStamina()/recoverStamina(), which enforce the 0..100 clamps.
class Fighter {
public:
    explicit Fighter(FighterProfile profile);
    virtual ~Fighter();
    Fighter(const Fighter&) = delete;
    Fighter& operator=(const Fighter&) = delete;

    // ---- polymorphic hook: every concrete fighter overrides this
    virtual SpecialMove specialAttack() const = 0;

    // ---- match setup
    void resetForMatch(float x, int facing);          // full HP/ST, clear everything
    void resetPositionForRound(float x, int facing);  // keep HP/ST, clear transient state
    void recoverBetweenRounds();                       // small HP + some ST back

    // ---- per-frame simulation (state machine: timers, attack phases, regen)
    void update(float dt);
    void setFacing(int facing);                        // +1 faces right, -1 faces left

    // ---- commands (return false if not allowed in the current state)
    void move(float dir, float dt, bool fastStep);     // x_new = x_old + v * dt
    void guard(bool on);
    bool dodge(DodgeKind kind);                        // slip (W) or duck (S)
    bool attack(AttackType type);                      // basic technique; buffered if busy
    bool useSpecial();                                 // calls specialAttack(), checks cost/cooldown

    // ---- being hit / resources
    void takeDamage(float hpDamage, Target target, float hitStun, float staminaDamage = 0.0f);
    void applyBlockStun(float seconds);
    void knockDown(float seconds);                     // goes to Knockdown state, then gets up
    void knockOut();
    void setVictory();
    void spendStamina(float amount);
    void recoverStamina(float amount);
    void interruptAttack();                            // cancels current attack/special chain
    void pushBack(float pixels);                       // knock-back away from facing direction
    void setX(float x) { x_ = x; }
    // Mastery growth: extra stamina recovery (0.05 = +5 %). Survives resetForMatch().
    void setStaminaRegenBonus(float bonus) { staminaRegenBonus_ = bonus < 0.0f ? 0.0f : bonus; }
    float staminaRegenBonus() const { return staminaRegenBonus_; }

    // ---- advanced rules (all inert unless setAdvancedRules(true); see docs/ADVANCED_COMBAT.md)
    void setAdvancedRules(bool on) { advanced_ = on; }
    bool advancedRules() const { return advanced_; }
    Stance stance() const { return stance_; }
    void setStance(Stance s) { stance_ = s; stanceTimer_ = 0.0f; }
    bool switchStance();                               // false if not allowed in the current state
    bool isSwitchingStance() const { return stanceTimer_ > 0.0f; }
    float stanceSwitchProgress() const;                // 0 when not switching
    bool feint(AttackType type);                       // fake startup of a strike: no hitbox, no damage
    bool isFeinting() const { return feint_; }
    bool popFeintRevealed();                           // a feint's startup ended during the last update
    int feintsThrown() const { return feintsThrown_; }
    // Pays a special's stamina and cooldown without starting it (advanced: grappling specials become
    // takedown attempts). Returns false if the special is not available now.
    bool consumeSpecial(SpecialKind& kind);
    // Outgoing damage multiplier from the stance relationship (1 when not applicable).
    float stanceDamageFactor(AttackType type, const Fighter& defender) const;
    // Lockout used by the advanced rules (failed takedown / clinch entry): fighter cannot act.
    void applyGrappleRecovery(float seconds);

    // ---- attack introspection for CombatSystem
    bool isAttackActive() const { return phase_ == AttackPhase::Active; }
    bool attackHasHit() const { return attackHasHit_; }
    void markAttackHit() { attackHasHit_ = true; }
    const AttackData& currentAttack() const { return currentAttack_; }
    AttackPhase attackPhase() const { return phase_; }
    float attackPhaseProgress() const;                 // 0..1 inside the current phase
    bool isPerformingSpecial() const { return specialActive_; }
    float specialCounterBonus() const { return specialActive_ ? currentSpecial_.counterBonus : 1.0f; }
    SpecialKind specialKind() const { return currentSpecial_.kind; }
    Box hurtbox() const;
    Box hitbox() const;                                // valid while isAttackActive()

    // Attacks started since the last call (for statistics / combo input). Returns false if none.
    bool popStartedAttack(AttackData& out, bool& wasSpecial);
    // Set when an attack's active window ended without connecting (for "MISS" popups).
    bool popWhiffed();

    // ---- getters
    float getHealth() const { return health_; }
    float getStamina() const { return stamina_; }
    float getHeadDamage() const { return headDamage_; }
    float getBodyDamage() const { return bodyDamage_; }
    float getLegDamage() const { return legDamage_; }
    bool isKnockedOut() const { return state_ == FighterState::Knockout || health_ <= 0.0f; }
    bool isDown() const { return state_ == FighterState::Knockdown || state_ == FighterState::Knockout; }
    bool isGuarding() const { return state_ == FighterState::Guarding; }
    bool isDodging() const { return state_ == FighterState::Dodging; }
    bool isInvulnerable() const { return invulnTimer_ > 0.0f; }
    DodgeKind dodgeKind() const { return dodgeKind_; }
    float timeSinceDodgeStart() const { return dodgeElapsed_; }
    bool isCounterable() const;                        // in startup/active of own attack
    bool canAct() const;                               // not stunned / down / mid-attack
    FighterState getState() const { return state_; }
    float getX() const { return x_; }
    int getFacing() const { return facing_; }
    float stateTime() const { return stateTime_; }     // seconds in the current state
    float specialCooldownLeft() const { return specialCooldown_; }
    float specialCooldownTotal() const;
    float hitFlashTimer() const { return hitFlash_; }
    int knockdownsSuffered() const { return knockdownCount_; }
    void resetKnockdownCount() { knockdownCount_ = 0; }
    const FighterProfile& profile() const { return profile_; }
    const std::string& getName() const { return profile_.shortName; }

    // Stamina band multiplier for outgoing damage (spec section 10).
    float staminaDamageFactor() const;
    // Stat-based multipliers.
    float powerFactor() const;     // ~0.85 .. 1.0
    float defenseFactor() const;   // damage-taken multiplier ~0.85 .. 1.0
    float moveSpeed() const;       // px/s after stamina & leg damage penalties

private:
    friend class CombatSystem;
    friend class Match;
    struct StartedRecord { AttackData attack; bool special; bool firstSpecialStep; };
    std::deque<StartedRecord> startedQueue_;
    bool exhausted_ = false;
    float recoveryPenalty_ = 0.0f;
    float health_ = 100.0f;
    float stamina_ = 100.0f;
    float headDamage_ = 0.0f;      // 0..100, tracked separately from health
    float bodyDamage_ = 0.0f;      // slows stamina regen
    float legDamage_ = 0.0f;       // slows movement

    void setState(FighterState s);
    void beginAttack(const AttackData& data);
    void advanceAttack(float dt);
    void finishAttack();

protected:
    FighterProfile profile_;
    float x_ = 0.0f;
    int facing_ = 1;
    FighterState state_ = FighterState::Idle;
    float stateTime_ = 0.0f;

    // attack state machine: Idle -> Startup -> Active -> Recovery -> Idle
    AttackData currentAttack_;
    AttackPhase phase_ = AttackPhase::None;
    float phaseTimer_ = 0.0f;
    bool attackHasHit_ = false;
    bool whiffed_ = false;
    bool specialActive_ = false;
    SpecialMove currentSpecial_;
    std::deque<AttackData> pendingSteps_;   // remaining special steps
    bool hasBufferedAttack_ = false;        // input buffering (one attack queued during recovery)
    AttackType bufferedAttack_ = AttackType::Jab;
    float bufferTimer_ = 0.0f;

    bool startedPending_ = false;
    AttackData startedAttack_;
    bool startedWasSpecial_ = false;

    float stunTimer_ = 0.0f;
    float dodgeElapsed_ = 0.0f;
    DodgeKind dodgeKind_ = DodgeKind::None;
    float invulnTimer_ = 0.0f;
    float specialCooldown_ = 0.0f;
    float regenDelay_ = 0.0f;               // seconds until stamina regen resumes
    float hitFlash_ = 0.0f;
    bool guardHeld_ = false;
    int knockdownCount_ = 0;
    float staminaRegenBonus_ = 0.0f;

    // advanced rules
    bool advanced_ = false;
    Stance stance_ = Stance::Orthodox;
    float stanceTimer_ = 0.0f;              // remaining switch time
    bool feint_ = false;
    bool feintRevealed_ = false;
    float feintCooldown_ = 0.0f;
    float feintChainTimer_ = 0.0f;
    int feintChain_ = 0;
    int feintsThrown_ = 0;
};
