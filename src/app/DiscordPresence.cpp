#include "app/DiscordPresence.h"

#include <SDL3/SDL.h>

#include <utility>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <chrono>
#include <cstring>
#include <ctime>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

namespace {
// Chaque message : type (32 bits), longueur (32 bits), puis le JSON
enum Opcode : uint32_t { kHandshake = 0, kFrame = 1, kClose = 2, kPing = 3, kPong = 4 };
constexpr uint32_t kMaxMessage = 64 * 1024;

constexpr int kRetryMs = 15000;    // Discord fermé : nouvel essai toutes les 15 s
constexpr int kAnswerMs = 100;     // en attente d'une réponse
constexpr int kConnectedMs = 2000; // connecté : on vérifie de temps en temps que Discord est là

// Texte d'un champ JSON ("" s'il est absent, nul ou d'un autre type)
std::string text(const json& j, const char* key) {
    if (!j.is_object()) return "";
    const auto it = j.find(key);
    return it != j.end() && it->is_string() ? it->get<std::string>() : "";
}

// Discord refuse les textes de plus de 128 caractères : on coupe, sans couper un accent en deux
std::string shorten(std::string s) {
    size_t n = 128;
    if (s.size() <= n) return s;
    while (n > 0 && ((unsigned char)s[n] & 0xC0) == 0x80) --n;
    s.resize(n);
    return s;
}

// Commande « voici le statut ». Sans jeu : retire le statut.
std::string activityCommand(const std::string* title, int64_t startedAt, uint64_t nonce) {
    json args = {{"pid", (int64_t)GetCurrentProcessId()}};
    if (title) {
        args["activity"] = {
            {"type", 0},                 // « Joue à »
            {"details", shorten(*title)},
            {"state", "Nintendo DS"},
            {"status_display_type", 2},  // dans la liste des membres : le titre du jeu, pas le nom du launcher
            {"timestamps", {{"start", startedAt}}},
        };
    }
    const json command = {{"cmd", "SET_ACTIVITY"}, {"args", args}, {"nonce", std::to_string(nonce)}};
    return command.dump(-1, ' ', false, json::error_handler_t::replace);
}
}  // namespace

DiscordPresence::DiscordPresence(std::string appId, std::string pipePrefix)
    : appId_(std::move(appId)), pipePrefix_(std::move(pipePrefix)) {}

DiscordPresence::~DiscordPresence() {
    if (!thread_.joinable()) return;
    {
        std::lock_guard lock(mutex_);
        stop_ = true;
    }
    wake_.notify_one();
    // Si le fil est bloqué dans une lecture ou une écriture (Discord figé), on l'interrompt
    const HANDLE thread = thread_.native_handle();
    while (WaitForSingleObject(thread, 200) == WAIT_TIMEOUT) CancelSynchronousIo(thread);
    thread_.join();
}

void DiscordPresence::setGame(const std::string& title) {
    if (appId_.empty()) {
        SDL_Log("[discord] pas d'identifiant d'application (kDiscordAppId) : statut non affiché");
        return;
    }
    {
        std::lock_guard lock(mutex_);
        wanted_ = Game{title, (int64_t)std::time(nullptr)};
        ++version_;
    }
    if (!thread_.joinable()) thread_ = std::thread([this] { run(); });
    wake_.notify_one();
}

void DiscordPresence::clear() {
    {
        std::lock_guard lock(mutex_);
        if (!wanted_) return;
        wanted_.reset();
        ++version_;
    }
    wake_.notify_one();
}

// ---------------------------------------------------------------------------
// Fil de travail
// ---------------------------------------------------------------------------
void DiscordPresence::run() {
    std::unique_lock lock(mutex_);
    while (!stop_) {
        if (!wanted_) {  // rien à montrer : pas de connexion, on dort jusqu'au prochain jeu
            lock.unlock();
            disconnect();
            lock.lock();
            wake_.wait(lock, [this] { return stop_ || wanted_; });
            continue;
        }
        const Game game = *wanted_;
        const uint64_t version = version_;
        lock.unlock();  // jamais de verrou pendant les échanges avec Discord
        const int waitMs = step(game, version);
        lock.lock();
        wake_.wait_for(lock, std::chrono::milliseconds(waitMs),
                       [&] { return stop_ || version_ != version; });
    }
    lock.unlock();
    disconnect();
}

int DiscordPresence::step(const Game& game, uint64_t version) {
    if (refusedVersion_ == version) return kRetryMs;  // refusé : on réessaiera au prochain jeu
    if (!pipe_) {
        if (!connect()) {
            if (missingVersion_ != version) SDL_Log("[discord] Discord n'est pas ouvert : nouvel essai régulier");
            missingVersion_ = version;
            return kRetryMs;
        }
        const json hello = {{"v", 1}, {"client_id", appId_}};
        if (!send(kHandshake, hello.dump())) {
            disconnect();
            return kRetryMs;
        }
    }
    if (!receive()) {
        // Soit Discord nous a refusés (déjà dans le journal), soit il s'est arrêté
        if (refused_) refusedVersion_ = version;
        else SDL_Log("[discord] connexion perdue");
        disconnect();
        return kRetryMs;
    }
    if (!ready_) return kAnswerMs;
    if (sentVersion_ != version) {
        if (!send(kFrame, activityCommand(&game.title, game.startedAt, version))) {
            disconnect();
            return kRetryMs;
        }
        sentVersion_ = version;
        return kAnswerMs;
    }
    return kConnectedMs;
}

bool DiscordPresence::connect() {
    for (int i = 0; i < 10; ++i) {  // plusieurs Discord ouverts = plusieurs tubes : on prend le premier
        const std::string name = pipePrefix_ + std::to_string(i);
        // SECURITY_ANONYMOUS : le programme en face ne peut pas agir en notre nom
        const HANDLE h = CreateFileA(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING,
                                     SECURITY_SQOS_PRESENT | SECURITY_ANONYMOUS, nullptr);
        if (h == INVALID_HANDLE_VALUE) continue;
        pipe_ = h;
        ready_ = refused_ = false;
        sentVersion_ = 0;
        return true;
    }
    return false;
}

void DiscordPresence::disconnect() {
    if (!pipe_) return;
    if (ready_ && send(kFrame, activityCommand(nullptr, 0, 0))) SDL_Log("[discord] statut retiré");
    CloseHandle(pipe_);
    pipe_ = nullptr;
    ready_ = false;
}

bool DiscordPresence::send(uint32_t opcode, const std::string& body) {
    // Un seul envoi pour l'en-tête et le texte : Discord attend le message d'un bloc
    const uint32_t header[2] = {opcode, (uint32_t)body.size()};  // petit-boutiste, comme le PC
    std::string message((const char*)header, sizeof(header));
    message += body;
    DWORD written = 0;
    return WriteFile(pipe_, message.data(), (DWORD)message.size(), &written, nullptr) && written == message.size();
}

bool DiscordPresence::receive() {
    auto readAll = [this](void* out, DWORD size) {
        for (DWORD done = 0; done < size;) {
            DWORD n = 0;
            if (!ReadFile(pipe_, (char*)out + done, size - done, &n, nullptr) || n == 0) return false;
            done += n;
        }
        return true;
    };
    for (;;) {
        DWORD available = 0;
        if (!PeekNamedPipe(pipe_, nullptr, 0, nullptr, &available, nullptr)) return false;
        if (available == 0) return true;  // rien de nouveau
        uint32_t header[2] = {};
        if (!readAll(header, sizeof(header)) || header[1] > kMaxMessage) return false;
        std::string body(header[1], '\0');
        if (!readAll(body.data(), header[1])) return false;
        handleMessage(header[0], body);
        if (header[0] == kClose) return false;
    }
}

void DiscordPresence::handleMessage(uint32_t opcode, const std::string& body) {
    if (opcode == kPing) {
        send(kPong, body);
        return;
    }
    const json j = json::parse(body, nullptr, false);  // false : pas d'exception si le texte est invalide
    if (opcode == kClose) {
        if (ready_) return;  // fermeture normale (Discord s'arrête), pas un refus
        refused_ = true;
        SDL_Log("[discord] refusé par Discord : %s (identifiant d'application : %s)", text(j, "message").c_str(),
                appId_.c_str());
        return;
    }
    if (opcode != kFrame || !j.is_object()) return;
    const std::string event = text(j, "evt");
    if (event == "READY") {
        ready_ = true;
        SDL_Log("[discord] connecté");
    } else if (event == "ERROR") {
        const auto data = j.find("data");
        SDL_Log("[discord] statut refusé : %s", data != j.end() ? text(*data, "message").c_str() : "?");
    } else if (text(j, "cmd") == "SET_ACTIVITY") {
        SDL_Log("[discord] statut affiché");
    }
}

#else
DiscordPresence::DiscordPresence(std::string appId, std::string pipePrefix)
    : appId_(std::move(appId)), pipePrefix_(std::move(pipePrefix)) {}
DiscordPresence::~DiscordPresence() = default;
void DiscordPresence::setGame(const std::string&) {}
void DiscordPresence::clear() {}
#endif
