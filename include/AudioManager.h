#pragma once
#include "raylib.h"
#include <string>
#include <unordered_map>

// Sound effects + background music/crowd loop. Owns raylib Sound/Music handles (RAII).
// Files come from assets/sounds/*.wav; a missing file is silently skipped.
class AudioManager {
public:
    AudioManager();
    ~AudioManager();
    AudioManager(const AudioManager&) = delete;
    AudioManager& operator=(const AudioManager&) = delete;

    void play(const std::string& name, float volume = 1.0f, float pitch = 1.0f);
    void playMusic(const std::string& name, float volume = 0.5f);  // loops; no-op if already playing
    void stopMusic();
    // Second looping layer (crowd ambience) that plays together with the music.
    void playAmbience(const std::string& name, float volume = 0.35f);
    void stopAmbience();
    void update();                                                // stream music; call every frame
    void setMasterMuted(bool muted);
    void setMusicMuted(bool muted);                               // music only (crowd/sfx stay)
    bool musicMuted() const { return musicMuted_; }
    bool muted() const { return muted_; }
    bool available() const { return ready_; }

private:
    std::unordered_map<std::string, Sound> sounds_;
    std::unordered_map<std::string, Music> music_;
    std::string currentMusic_;
    std::string currentAmbience_;
    bool ready_ = false;
    bool muted_ = false;
    bool musicMuted_ = false;
    float musicVolume_ = 0.5f;
};
