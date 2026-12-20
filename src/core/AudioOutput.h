#pragma once
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

// Envoie le son du cœur à la carte son (SDL3 rééchantillonne automatiquement).
//
// Asservissement : le jeu est cadencé par la minuterie du PC, la carte son par sa
// propre horloge, et les deux ne vont jamais exactement à la même vitesse. Sans
// correction, la file de son finit par se vider (clic) ou par déborder (son jeté, clic).
// On vise donc environ kTargetMs de son en attente et on joue le son très légèrement
// plus vite ou plus lentement (au plus ±kMaxRatioDelta, inaudible) pour y rester.
class AudioOutput {
public:
    AudioOutput() = default;
    ~AudioOutput() { close(); }
    AudioOutput(const AudioOutput&) = delete;
    AudioOutput& operator=(const AudioOutput&) = delete;

    bool open(double sampleRate) {
        close();
        SDL_AudioSpec spec{SDL_AUDIO_S16, 2, (int)std::lround(sampleRate)};
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!stream_) { SDL_Log("[audio] %s", SDL_GetError()); return false; }
        bytesPerMs_ = spec.freq * kBytesPerFrame / 1000.0;
        targetBytes_ = kTargetMs * bytesPerMs_;
        avgQueued_ = 0.0;
        integral_ = 0.0;
        ratio_ = 1.0;
        primed_ = false;  // la carte son attend d'avoir une réserve avant de jouer
        underruns_ = overflows_ = 0;
        framesPushed_ = 0;
        statsStartNs_ = SDL_GetTicksNS();
        SDL_SetAudioStreamGain(stream_, gain_);
        updateDevice();
        SDL_Log("[audio] %d Hz, réserve visée %d ms", spec.freq, kTargetMs);
        return true;
    }

    void close() {
        if (stream_) SDL_DestroyAudioStream(stream_);
        stream_ = nullptr;
    }

    void push(const int16_t* data, size_t frames) {
        if (!stream_) return;
        const int queued = SDL_GetAudioStreamQueued(stream_);

        if (queued > kMaxMs * bytesPerMs_) {
            // Très gros retard de la carte son (ne devrait plus arriver) : on repart de zéro
            SDL_ClearAudioStream(stream_);
            ++overflows_;
            restartPriming();
        } else if (primed_ && queued == 0) {
            // La carte son a tout joué : trou dans le son. On reconstitue la réserve
            // avant de reprendre, pour un seul petit silence plutôt qu'une série de clics.
            ++underruns_;
            restartPriming();
        }

        SDL_PutAudioStreamData(stream_, data, (int)(frames * kBytesPerFrame));
        framesPushed_ += frames;

        if (!primed_ && SDL_GetAudioStreamQueued(stream_) >= targetBytes_) {
            primed_ = true;
            avgQueued_ = targetBytes_;
            updateDevice();
        }
        if (primed_) adjustRatio(queued);
        logStats();
    }

    // Volume de 0 à 1. On l'élève au carré : l'oreille perçoit le volume de façon
    // logarithmique, une échelle linéaire semblerait ne rien changer au-dessus de 50 %.
    void setVolume(float volume) {
        gain_ = volume * volume;
        if (stream_) SDL_SetAudioStreamGain(stream_, gain_);
    }

    void pause(bool paused) {
        paused_ = paused;
        updateDevice();
    }

private:
    static constexpr int kBytesPerFrame = 2 * sizeof(int16_t);  // stéréo 16 bits
    static constexpr int kTargetMs = 60;                     // réserve visée
    static constexpr int kMaxMs = 250;                       // au-delà : on vide la file
    static constexpr double kMaxRatioDelta = 0.005;          // correction maximale : ±0,5 %
    static constexpr double kSmoothing = 0.05;               // poids d'une nouvelle mesure
    static constexpr double kIntegralGain = 3e-6;            // par paquet (~60 / s) : lent, sans oscillation
    static constexpr Uint64 kStatsPeriodNs = 15'000'000'000ULL;

    // La carte son ne joue que si le jeu n'est pas en pause et que la réserve est prête.
    void updateDevice() {
        if (!stream_) return;
        if (paused_ || !primed_) SDL_PauseAudioStreamDevice(stream_);
        else SDL_ResumeAudioStreamDevice(stream_);
    }

    void restartPriming() {
        primed_ = false;
        updateDevice();
    }

    // Régulateur : réserve trop pleine -> on joue un peu plus vite (ratio > 1, la file
    // se vide) ; trop vide -> un peu plus lentement.
    //  - terme proportionnel : réagit tout de suite, proportionnellement à l'écart ;
    //  - terme intégral : accumule lentement un écart qui dure (ex. jeu un peu plus lent
    //    que prévu) pour le compenser entièrement et ramener la réserve sur la cible.
    void adjustRatio(int queuedBytes) {
        // Moyenne glissante : la carte son prélève le son par paquets, la mesure brute oscille
        avgQueued_ += (queuedBytes - avgQueued_) * kSmoothing;
        const double error = (avgQueued_ - targetBytes_) / targetBytes_;  // 0 = pile sur la cible
        integral_ = std::clamp(integral_ + error * kIntegralGain, -kMaxRatioDelta, kMaxRatioDelta);
        ratio_ = 1.0 + std::clamp(error * kMaxRatioDelta + integral_, -kMaxRatioDelta, kMaxRatioDelta);
        SDL_SetAudioStreamFrequencyRatio(stream_, (float)ratio_);
        minRatio_ = std::min(minRatio_, ratio_);
        maxRatio_ = std::max(maxRatio_, ratio_);
    }

    // Toutes les 15 s : état de l'asservissement dans la console (sert à vérifier).
    void logStats() {
        const Uint64 now = SDL_GetTicksNS();
        if (now - statsStartNs_ < kStatsPeriodNs) return;
        // Son réellement produit par le jeu, en échantillons par seconde (à comparer à la fréquence nominale)
        const double producedHz = framesPushed_ / ((now - statsStartNs_) / 1e9);
        SDL_Log("[audio] réserve %.0f ms, vitesse %+.3f %% (min %+.3f, max %+.3f), produit %.0f Hz, trous %d, "
                "débordements %d",
                avgQueued_ / bytesPerMs_, (ratio_ - 1.0) * 100.0, (minRatio_ - 1.0) * 100.0,
                (maxRatio_ - 1.0) * 100.0, producedHz, underruns_, overflows_);
        statsStartNs_ = now;
        framesPushed_ = 0;
        minRatio_ = maxRatio_ = ratio_;
        underruns_ = overflows_ = 0;
    }

    SDL_AudioStream* stream_ = nullptr;
    float gain_ = 1.0f;  // gardé pour l'appliquer aussi à un flux ouvert plus tard
    bool paused_ = false;
    bool primed_ = false;
    double bytesPerMs_ = 0.0;
    double targetBytes_ = 0.0;
    double avgQueued_ = 0.0;
    double integral_ = 0.0;  // part intégrale de la correction
    double ratio_ = 1.0, minRatio_ = 1.0, maxRatio_ = 1.0;
    int underruns_ = 0, overflows_ = 0;
    Uint64 statsStartNs_ = 0;
    size_t framesPushed_ = 0;
};
