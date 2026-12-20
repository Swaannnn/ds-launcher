#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "libretro.h"

// Charge un cœur libretro (DLL) et fait le lien entre ses callbacks C
// et le reste du launcher (vidéo, audio, entrées).
class LibretroCore {
public:
    struct Callbacks {
        // Image prête : data peut être nullptr (= réafficher l'image précédente).
        std::function<void(const void* data, unsigned w, unsigned h, size_t pitch)> video;
        // Échantillons stéréo int16 entrelacés (L, R, L, R...), 'frames' paires.
        std::function<void(const int16_t* data, size_t frames)> audio;
        std::function<void()> inputPoll;
        std::function<int16_t(unsigned port, unsigned device, unsigned index, unsigned id)> inputState;
        // Multijoueur (netpacket) : le cœur envoie un paquet à un joueur (0xFFFF = à tous)...
        std::function<void(const void* data, size_t size, uint16_t to)> netSend;
        // ...ou demande à lire tout de suite les paquets arrivés (il attend une réponse).
        std::function<void()> netPoll;
    };

    LibretroCore(std::string systemDir, std::string saveDir);
    ~LibretroCore();
    LibretroCore(const LibretroCore&) = delete;
    LibretroCore& operator=(const LibretroCore&) = delete;

    bool loadCore(const std::string& dllPath);
    bool loadGame(const std::string& romPath);
    void unloadGame();
    void runFrame();
    void reset();

    // Save states : copie complète de l'état de l'émulateur (RAM, CPU, écrans...).
    bool serialize(std::vector<uint8_t>& out);
    bool unserialize(const std::vector<uint8_t>& data);

    const retro_system_av_info& avInfo() const { return av_; }
    retro_pixel_format pixelFormat() const { return pixelFormat_; }
    // Rotation demandée par le cœur (SET_ROTATION) : nombre de quarts de tour dans le sens
    // inverse des aiguilles d'une montre (0 à 3). Le cœur envoie ses images non tournées.
    unsigned rotation() const { return rotation_; }
    bool gameLoaded() const { return gameLoaded_; }

    // Options du cœur (clé -> valeur). Une valeur posée avant loadCore()
    // est conservée : elle remplace la valeur par défaut annoncée par le cœur.
    void setOption(const std::string& key, const std::string& value);
    const std::unordered_map<std::string, std::string>& options() const { return options_; }

    // Pseudo du joueur (GET_USERNAME). Vide : le cœur n'en reçoit pas.
    void setUsername(std::string name) { username_ = std::move(name); }

    // --- Multijoueur : interface « netpacket » annoncée par le cœur (voir net/NetSession.h).
    // Le launcher transporte les paquets ; le cœur émule le sans-fil de la console.
    bool supportsNetplay() const { return netpacket_.start && netpacket_.receive; }
    void netStart(uint16_t ownId);  // 0 = hôte, 1 = invité
    void netReceive(const void* data, size_t size, uint16_t from);
    void netStop();
    void netConnected(uint16_t id);     // hôte : un joueur arrive
    void netDisconnected(uint16_t id);  // hôte : le joueur est parti
    void netFramePoll();                // à chaque image, avant runFrame

    Callbacks cb;

private:
    // --- Callbacks C transmis au cœur (fonctions statiques -> instance unique) ---
    static LibretroCore* s_instance;
    static bool    RETRO_CALLCONV envCb(unsigned cmd, void* data);
    static void    RETRO_CALLCONV videoCb(const void* data, unsigned w, unsigned h, size_t pitch);
    static void    RETRO_CALLCONV audioSampleCb(int16_t left, int16_t right);
    static size_t  RETRO_CALLCONV audioBatchCb(const int16_t* data, size_t frames);
    static void    RETRO_CALLCONV inputPollCb();
    static int16_t RETRO_CALLCONV inputStateCb(unsigned port, unsigned device, unsigned index, unsigned id);
    static void    RETRO_CALLCONV logCb(enum retro_log_level level, const char* fmt, ...);
    static void    RETRO_CALLCONV netSendCb(int flags, const void* buf, size_t len, uint16_t clientId);
    static void    RETRO_CALLCONV netPollCb();

    bool environment(unsigned cmd, void* data);
    // Option annoncée par le cœur : valeur par défaut et valeurs possibles ("a|b|c", peut être vide).
    void registerDefault(const char* key, const char* value, const std::string& allowed);
    template <class Def> void registerDefinitions(const Def* d);  // options v1 / v2

    // --- Fonctions exportées par la DLL ---
    void* handle_ = nullptr;
    decltype(&retro_init)                    fInit_ = nullptr;
    decltype(&retro_deinit)                  fDeinit_ = nullptr;
    decltype(&retro_api_version)             fApiVersion_ = nullptr;
    decltype(&retro_get_system_info)         fGetSystemInfo_ = nullptr;
    decltype(&retro_get_system_av_info)      fGetAvInfo_ = nullptr;
    decltype(&retro_set_environment)         fSetEnvironment_ = nullptr;
    decltype(&retro_set_video_refresh)       fSetVideo_ = nullptr;
    decltype(&retro_set_audio_sample)        fSetAudioSample_ = nullptr;
    decltype(&retro_set_audio_sample_batch)  fSetAudioBatch_ = nullptr;
    decltype(&retro_set_input_poll)          fSetInputPoll_ = nullptr;
    decltype(&retro_set_input_state)         fSetInputState_ = nullptr;
    decltype(&retro_load_game)               fLoadGame_ = nullptr;
    decltype(&retro_unload_game)             fUnloadGame_ = nullptr;
    decltype(&retro_run)                     fRun_ = nullptr;
    decltype(&retro_reset)                   fReset_ = nullptr;
    decltype(&retro_serialize_size)          fSerializeSize_ = nullptr;
    decltype(&retro_serialize)               fSerialize_ = nullptr;
    decltype(&retro_unserialize)             fUnserialize_ = nullptr;

    std::string systemDir_, saveDir_;
    std::vector<uint8_t> romData_;
    std::string romPath_;
    retro_system_av_info av_{};
    retro_pixel_format pixelFormat_ = RETRO_PIXEL_FORMAT_0RGB1555; // défaut libretro
    unsigned rotation_ = 0;
    bool initialized_ = false;
    bool gameLoaded_ = false;

    std::unordered_map<std::string, std::string> options_;
    std::unordered_set<std::string> userOptions_;
    bool optionsDirty_ = false;
    std::unordered_set<unsigned> unknownCmdsLogged_;

    std::string username_;
    retro_netpacket_callback netpacket_{};
    std::string netProtocol_;  // copie de netpacket_.protocol_version
    bool netStarted_ = false;
};
