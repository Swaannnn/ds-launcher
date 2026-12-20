#include "LibretroCore.h"

#include <SDL3/SDL.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>

LibretroCore* LibretroCore::s_instance = nullptr;

LibretroCore::LibretroCore(std::string systemDir, std::string saveDir)
    : systemDir_(std::move(systemDir)), saveDir_(std::move(saveDir)) {
    s_instance = this;  // libretro n'a pas de "user data" : une seule instance à la fois
}

LibretroCore::~LibretroCore() {
    unloadGame();
    if (initialized_ && fDeinit_) fDeinit_();
    if (handle_) SDL_UnloadObject(static_cast<SDL_SharedObject*>(handle_));
    if (s_instance == this) s_instance = nullptr;
}

// ---------------------------------------------------------------------------
// Chargement de la DLL
// ---------------------------------------------------------------------------
template <typename T>
static bool loadSym(void* handle, T& fn, const char* name) {
    fn = reinterpret_cast<T>(SDL_LoadFunction(static_cast<SDL_SharedObject*>(handle), name));
    if (!fn) SDL_Log("[core] fonction manquante : %s", name);
    return fn != nullptr;
}

bool LibretroCore::loadCore(const std::string& dllPath) {
    handle_ = SDL_LoadObject(dllPath.c_str());
    if (!handle_) {
        SDL_Log("[core] impossible de charger %s : %s", dllPath.c_str(), SDL_GetError());
        return false;
    }
    bool ok = true;
    ok &= loadSym(handle_, fInit_, "retro_init");
    ok &= loadSym(handle_, fDeinit_, "retro_deinit");
    ok &= loadSym(handle_, fApiVersion_, "retro_api_version");
    ok &= loadSym(handle_, fGetSystemInfo_, "retro_get_system_info");
    ok &= loadSym(handle_, fGetAvInfo_, "retro_get_system_av_info");
    ok &= loadSym(handle_, fSetEnvironment_, "retro_set_environment");
    ok &= loadSym(handle_, fSetVideo_, "retro_set_video_refresh");
    ok &= loadSym(handle_, fSetAudioSample_, "retro_set_audio_sample");
    ok &= loadSym(handle_, fSetAudioBatch_, "retro_set_audio_sample_batch");
    ok &= loadSym(handle_, fSetInputPoll_, "retro_set_input_poll");
    ok &= loadSym(handle_, fSetInputState_, "retro_set_input_state");
    ok &= loadSym(handle_, fLoadGame_, "retro_load_game");
    ok &= loadSym(handle_, fUnloadGame_, "retro_unload_game");
    ok &= loadSym(handle_, fRun_, "retro_run");
    ok &= loadSym(handle_, fReset_, "retro_reset");
    ok &= loadSym(handle_, fSerializeSize_, "retro_serialize_size");
    ok &= loadSym(handle_, fSerialize_, "retro_serialize");
    ok &= loadSym(handle_, fUnserialize_, "retro_unserialize");
    if (!ok) return false;

    if (fApiVersion_() != RETRO_API_VERSION) {
        SDL_Log("[core] version d'API inattendue : %u", fApiVersion_());
        return false;
    }

    // L'ordre compte : set_environment AVANT retro_init.
    fSetEnvironment_(envCb);
    fSetVideo_(videoCb);
    fSetAudioSample_(audioSampleCb);
    fSetAudioBatch_(audioBatchCb);
    fSetInputPoll_(inputPollCb);
    fSetInputState_(inputStateCb);
    fInit_();
    initialized_ = true;

    retro_system_info info{};
    fGetSystemInfo_(&info);
    SDL_Log("[core] %s %s (extensions : %s)", info.library_name, info.library_version,
            info.valid_extensions ? info.valid_extensions : "?");
    return true;
}

bool LibretroCore::loadGame(const std::string& romPath) {
    retro_system_info info{};
    fGetSystemInfo_(&info);

    romPath_ = romPath;
    retro_game_info game{};
    game.path = romPath_.c_str();

    // Si le cœur ne lit pas le fichier lui-même, on lui donne le contenu en mémoire.
    if (!info.need_fullpath) {
        size_t size = 0;
        void* data = SDL_LoadFile(romPath.c_str(), &size);
        if (!data) {
            SDL_Log("[core] lecture impossible : %s", SDL_GetError());
            return false;
        }
        romData_.assign(static_cast<uint8_t*>(data), static_cast<uint8_t*>(data) + size);
        SDL_free(data);
        game.data = romData_.data();
        game.size = romData_.size();
    }

    if (!fLoadGame_(&game)) {
        SDL_Log("[core] retro_load_game a échoué pour %s", romPath.c_str());
        return false;
    }
    fGetAvInfo_(&av_);
    gameLoaded_ = true;
    SDL_Log("[core] jeu chargé : %ux%u (max %ux%u), %.3f fps, %.0f Hz",
            av_.geometry.base_width, av_.geometry.base_height,
            av_.geometry.max_width, av_.geometry.max_height,
            av_.timing.fps, av_.timing.sample_rate);
    return true;
}

void LibretroCore::unloadGame() {
    netStop();  // la session multijoueur s'arrête avant le jeu
    if (gameLoaded_ && fUnloadGame_) fUnloadGame_();  // indispensable : écrit les sauvegardes
    gameLoaded_ = false;
    romData_.clear();
}

void LibretroCore::runFrame() { if (gameLoaded_) fRun_(); }
void LibretroCore::reset()    { if (gameLoaded_) fReset_(); }

bool LibretroCore::serialize(std::vector<uint8_t>& out) {
    if (!gameLoaded_) return false;
    const size_t size = fSerializeSize_();  // à redemander à chaque fois : peut changer selon le jeu
    if (size == 0) {
        SDL_Log("[core] save state impossible : le cœur annonce une taille de 0");
        return false;
    }
    out.resize(size);
    if (!fSerialize_(out.data(), size)) {
        SDL_Log("[core] retro_serialize a échoué (%zu octets)", size);
        return false;
    }
    return true;
}

bool LibretroCore::unserialize(const std::vector<uint8_t>& data) {
    if (!gameLoaded_ || data.empty()) return false;
    if (!fUnserialize_(data.data(), data.size())) {
        SDL_Log("[core] retro_unserialize a refusé l'état (%zu octets, attendu %zu)", data.size(),
                fSerializeSize_());
        return false;
    }
    return true;
}

void LibretroCore::setOption(const std::string& key, const std::string& value) {
    options_[key] = value;
    userOptions_.insert(key);
    optionsDirty_ = true;
}

void LibretroCore::registerDefault(const char* key, const char* value, const std::string& allowed) {
    if (!key || !value) return;
    if (userOptions_.count(key)) {
        // Le launcher a imposé une valeur : on vérifie que le cœur la connaît
        const std::string& chosen = options_[key];
        const bool known = allowed.empty() || ("|" + allowed + "|").find("|" + chosen + "|") != std::string::npos;
        if (known) {
            SDL_Log("[option] %s = %s (imposée par le launcher ; valeurs : %s)", key, chosen.c_str(), allowed.c_str());
            return;
        }
        SDL_Log("[option] %s : valeur imposée '%s' inconnue du cœur, défaut '%s' gardé (valeurs : %s)", key,
                chosen.c_str(), value, allowed.c_str());
    }
    options_[key] = value;
    SDL_Log("[option] %s = %s (valeurs : %s)", key, value, allowed.c_str());
}

// Définitions d'options v1 et v2 : même forme (clé, valeurs, valeur par défaut).
template <class Def>
void LibretroCore::registerDefinitions(const Def* d) {
    for (; d && d->key; ++d) {
        std::string allowed;
        for (int i = 0; i < RETRO_NUM_CORE_OPTION_VALUES_MAX && d->values[i].value; ++i)
            allowed += (i ? "|" : "") + std::string(d->values[i].value);
        registerDefault(d->key, d->default_value ? d->default_value : d->values[0].value, allowed);
    }
}

// ---------------------------------------------------------------------------
// Callbacks statiques -> instance
// ---------------------------------------------------------------------------
bool RETRO_CALLCONV LibretroCore::envCb(unsigned cmd, void* data) {
    return s_instance ? s_instance->environment(cmd, data) : false;
}

void RETRO_CALLCONV LibretroCore::videoCb(const void* data, unsigned w, unsigned h, size_t pitch) {
    if (s_instance && s_instance->cb.video) s_instance->cb.video(data, w, h, pitch);
}

void RETRO_CALLCONV LibretroCore::audioSampleCb(int16_t left, int16_t right) {
    const int16_t frame[2] = {left, right};
    if (s_instance && s_instance->cb.audio) s_instance->cb.audio(frame, 1);
}

size_t RETRO_CALLCONV LibretroCore::audioBatchCb(const int16_t* data, size_t frames) {
    if (s_instance && s_instance->cb.audio) s_instance->cb.audio(data, frames);
    return frames;
}

void RETRO_CALLCONV LibretroCore::inputPollCb() {
    if (s_instance && s_instance->cb.inputPoll) s_instance->cb.inputPoll();
}

int16_t RETRO_CALLCONV LibretroCore::inputStateCb(unsigned port, unsigned device, unsigned index, unsigned id) {
    if (s_instance && s_instance->cb.inputState) return s_instance->cb.inputState(port, device, index, id);
    return 0;
}

void RETRO_CALLCONV LibretroCore::logCb(enum retro_log_level level, const char* fmt, ...) {
    char buf[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    size_t n = strlen(buf);
    if (n && buf[n - 1] == '\n') buf[n - 1] = '\0';

    // Détails de la puce sans-fil (changements de canal, radio allumée/éteinte...) : un millier
    // de lignes par minute en partie à deux, sans intérêt pour nous.
    if (level == RETRO_LOG_DEBUG &&
        (strncmp(buf, "[melonDS] wifi:", 15) == 0 || strncmp(buf, "[melonDS] received frame", 24) == 0))
        return;
    // Même message plusieurs fois de suite (ex. « Timeout while waiting for packet » toutes les
    // 25 ms quand l'autre joueur est en pause) : on compte au lieu de tout écrire.
    static std::string last;
    static unsigned repeats = 0;
    if (last == buf) {
        ++repeats;
        return;
    }
    if (repeats) SDL_Log("[core] (message précédent répété %u fois)", repeats);
    last = buf;
    repeats = 0;

    static const char* names[] = {"DEBUG", "INFO", "WARN", "ERROR"};
    SDL_Log("[core][%s] %s", names[static_cast<unsigned>(level) < 4 ? level : 3], buf);
}

// ---------------------------------------------------------------------------
// Multijoueur (netpacket)
// ---------------------------------------------------------------------------
// Le cœur appelle ces deux fonctions pendant retro_run (ou pendant nos appels netpacket_.*).
void RETRO_CALLCONV LibretroCore::netSendCb(int /*flags*/, const void* buf, size_t len, uint16_t clientId) {
    // Les drapeaux (fiable, « envoyer maintenant »...) sont ignorés : tout part tout de suite, en UDP.
    if (s_instance && s_instance->cb.netSend) s_instance->cb.netSend(buf, len, clientId);
}

void RETRO_CALLCONV LibretroCore::netPollCb() {
    if (s_instance && s_instance->cb.netPoll) s_instance->cb.netPoll();
}

void LibretroCore::netStart(uint16_t ownId) {
    if (!supportsNetplay()) return;
    if (netStarted_) netStop();
    SDL_Log("[réseau] session ouverte chez le cœur (%s)", ownId == 0 ? "hôte" : "invité");
    netpacket_.start(ownId, netSendCb, netPollCb);
    netStarted_ = true;
}

void LibretroCore::netReceive(const void* data, size_t size, uint16_t from) {
    if (netStarted_) netpacket_.receive(data, size, from);
}

void LibretroCore::netStop() {
    if (!netStarted_) return;
    netStarted_ = false;
    if (netpacket_.stop) netpacket_.stop();
    SDL_Log("[réseau] session fermée chez le cœur");
}

void LibretroCore::netConnected(uint16_t id) {
    if (netStarted_ && netpacket_.connected) netpacket_.connected(id);
}

void LibretroCore::netDisconnected(uint16_t id) {
    if (netStarted_ && netpacket_.disconnected) netpacket_.disconnected(id);
}

void LibretroCore::netFramePoll() {
    if (netStarted_ && netpacket_.poll) netpacket_.poll();
}

// ---------------------------------------------------------------------------
// Environment : les "questions" du cœur au frontend
// ---------------------------------------------------------------------------
bool LibretroCore::environment(unsigned cmd, void* data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *static_cast<bool*>(data) = true;
        return true;

    case RETRO_ENVIRONMENT_SET_ROTATION: {
        // Dispositions « tournées » de melonDS DS : c'est au launcher de faire tourner l'image
        const unsigned r = *static_cast<const unsigned*>(data) % 4;
        if (r != rotation_) SDL_Log("[vidéo] rotation demandée par le cœur : %u × 90° (sens inverse des aiguilles)", r);
        rotation_ = r;
        return true;
    }

    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: {
        auto fmt = *static_cast<const retro_pixel_format*>(data);
        if (fmt != RETRO_PIXEL_FORMAT_XRGB8888 && fmt != RETRO_PIXEL_FORMAT_RGB565 &&
            fmt != RETRO_PIXEL_FORMAT_0RGB1555)
            return false;
        pixelFormat_ = fmt;
        return true;
    }

    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
        *static_cast<const char**>(data) = systemDir_.c_str();
        return true;

    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *static_cast<const char**>(data) = saveDir_.c_str();
        return true;

    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE:
        static_cast<retro_log_callback*>(data)->log = logCb;
        return true;

    case RETRO_ENVIRONMENT_GET_LANGUAGE:
        *static_cast<unsigned*>(data) = RETRO_LANGUAGE_FRENCH;
        return true;

    case RETRO_ENVIRONMENT_SET_HW_RENDER:
        // On refuse le rendu OpenGL/Vulkan : le cœur doit passer en rendu logiciel.
        SDL_Log("[core] rendu matériel demandé -> refusé (rendu logiciel)");
        return false;

    case RETRO_ENVIRONMENT_SET_GEOMETRY:
        av_.geometry = *static_cast<const retro_game_geometry*>(data);
        return true;

    case RETRO_ENVIRONMENT_SET_SYSTEM_AV_INFO:
        av_ = *static_cast<const retro_system_av_info*>(data);
        return true;

    case RETRO_ENVIRONMENT_GET_USERNAME:
        // melonDS DS s'en sert pour le nom de la console et, en multijoueur, pour son adresse MAC
        if (username_.empty()) return false;
        *static_cast<const char**>(data) = username_.c_str();
        return true;

    case RETRO_ENVIRONMENT_SET_NETPACKET_INTERFACE: {
        // Le cœur sait jouer à plusieurs : il nous dit comment lui passer les paquets
        auto* nc = static_cast<const retro_netpacket_callback*>(data);
        netpacket_ = nc ? *nc : retro_netpacket_callback{};
        netProtocol_ = (nc && nc->protocol_version) ? nc->protocol_version : "";
        netpacket_.protocol_version = netProtocol_.c_str();
        SDL_Log("[réseau] le cœur gère le multijoueur sans-fil%s%s", netProtocol_.empty() ? "" : " ; protocole ",
                netProtocol_.c_str());
        return true;
    }

    case RETRO_ENVIRONMENT_SET_MESSAGE: {
        auto* msg = static_cast<const retro_message*>(data);
        SDL_Log("[core][message] %s", msg->msg);
        return true;
    }

    // ----- Options du cœur -----
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION:
        *static_cast<unsigned*>(data) = 2;
        return true;

    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2: {
        auto* opts = static_cast<const retro_core_options_v2*>(data);
        registerDefinitions(opts ? opts->definitions : nullptr);
        return true;
    }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2_INTL: {
        auto* intl = static_cast<const retro_core_options_v2_intl*>(data);
        return environment(RETRO_ENVIRONMENT_SET_CORE_OPTIONS_V2, intl->us);
    }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS: {
        registerDefinitions(static_cast<const retro_core_option_definition*>(data));
        return true;
    }
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL: {
        auto* intl = static_cast<const retro_core_options_intl*>(data);
        return environment(RETRO_ENVIRONMENT_SET_CORE_OPTIONS, intl->us);
    }
    case RETRO_ENVIRONMENT_SET_VARIABLES: {
        // Ancien format : value = "Description; valeur1|valeur2|..." -> défaut = valeur1
        for (auto* v = static_cast<const retro_variable*>(data); v && v->key; ++v) {
            std::string s = v->value ? v->value : "";
            auto semi = s.find("; ");
            if (semi == std::string::npos) continue;
            const std::string allowed = s.substr(semi + 2);
            const std::string first = allowed.substr(0, allowed.find('|'));
            registerDefault(v->key, first.c_str(), allowed);
        }
        return true;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        auto* var = static_cast<retro_variable*>(data);
        auto it = options_.find(var->key);
        var->value = (it != options_.end()) ? it->second.c_str() : nullptr;
        return it != options_.end();
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *static_cast<bool*>(data) = optionsDirty_;
        optionsDirty_ = false;
        return true;

    default:
        // Commande non gérée : on la note une seule fois pour savoir quoi implémenter ensuite.
        if (unknownCmdsLogged_.insert(cmd).second)
            SDL_Log("[env] commande non gérée : %u%s", cmd & ~RETRO_ENVIRONMENT_EXPERIMENTAL,
                    (cmd & RETRO_ENVIRONMENT_EXPERIMENTAL) ? " (expérimentale)" : "");
        return false;
    }
}
