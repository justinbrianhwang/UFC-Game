#include "AudioManager.h"
#include "ResourceManager.h"

namespace {
const char* kSounds[] = {"punch", "punch_heavy", "kick", "block", "whoosh", "bell", "knockout",
                         "crowd_cheer", "ui_move", "ui_select", "special", nullptr};
const char* kMusic[] = {"menu_music", "battle_music", "victory_music", "crowd", nullptr};

// First existing file among <name>.mp3 / .ogg / .wav (user-supplied music may be any of these).
std::string findAudio(const std::string& name) {
    for (const char* ext : {".mp3", ".ogg", ".wav"}) {
        std::string path = ResourceManager::assetPath("sounds/" + name + ext);
        if (FileExists(path.c_str())) return path;
    }
    return {};
}
}  // namespace

AudioManager::AudioManager() {
    ready_ = IsAudioDeviceReady();
    if (!ready_) return;
    for (int i = 0; kSounds[i]; ++i) {
        std::string path = ResourceManager::assetPath(std::string("sounds/") + kSounds[i] + ".wav");
        if (!FileExists(path.c_str())) continue;
        Sound s = LoadSound(path.c_str());
        if (s.frameCount > 0) sounds_[kSounds[i]] = s;
    }
    for (int i = 0; kMusic[i]; ++i) {
        std::string path = findAudio(kMusic[i]);
        if (path.empty()) continue;
        Music m = LoadMusicStream(path.c_str());
        if (m.frameCount > 0) {
            m.looping = true;
            music_[kMusic[i]] = m;
        }
    }
}

AudioManager::~AudioManager() {
    for (auto& [k, s] : sounds_) UnloadSound(s);
    for (auto& [k, m] : music_) {
        StopMusicStream(m);
        UnloadMusicStream(m);
    }
}

void AudioManager::play(const std::string& name, float volume, float pitch) {
    auto it = sounds_.find(name);
    if (it == sounds_.end() || muted_) return;
    SetSoundVolume(it->second, volume);
    SetSoundPitch(it->second, pitch);
    PlaySound(it->second);
}

void AudioManager::playMusic(const std::string& name, float volume) {
    musicVolume_ = volume;
    const float v = musicMuted_ ? 0.0f : volume;
    if (currentMusic_ == name) {
        auto it = music_.find(name);
        if (it != music_.end()) SetMusicVolume(it->second, v);
        return;
    }
    stopMusic();
    auto it = music_.find(name);
    if (it == music_.end()) return;
    SetMusicVolume(it->second, v);
    PlayMusicStream(it->second);
    currentMusic_ = name;
}

void AudioManager::stopMusic() {
    auto it = music_.find(currentMusic_);
    if (it != music_.end()) StopMusicStream(it->second);
    currentMusic_.clear();
}

void AudioManager::playAmbience(const std::string& name, float volume) {
    if (currentAmbience_ == name) return;
    stopAmbience();
    auto it = music_.find(name);
    if (it == music_.end() || name == currentMusic_) return;
    SetMusicVolume(it->second, volume);
    PlayMusicStream(it->second);
    currentAmbience_ = name;
}

void AudioManager::stopAmbience() {
    auto it = music_.find(currentAmbience_);
    if (it != music_.end()) StopMusicStream(it->second);
    currentAmbience_.clear();
}

void AudioManager::update() {
    auto it = music_.find(currentMusic_);
    if (it != music_.end()) UpdateMusicStream(it->second);
    auto amb = music_.find(currentAmbience_);
    if (amb != music_.end()) UpdateMusicStream(amb->second);
}

void AudioManager::setMusicMuted(bool muted) {
    musicMuted_ = muted;
    auto it = music_.find(currentMusic_);
    if (it != music_.end()) SetMusicVolume(it->second, muted ? 0.0f : musicVolume_);
}

void AudioManager::setMasterMuted(bool muted) {
    muted_ = muted;
    SetMasterVolume(muted ? 0.0f : 1.0f);
}
