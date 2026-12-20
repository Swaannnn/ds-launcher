#pragma once
#include <SDL3/SDL.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

// Sons de l'interface (bibliothèque, réglages, menu pause), joués sur un flux audio
// à part : ils ne passent pas par l'asservissement du son du jeu (AudioOutput).
//
// Les sons sont fabriqués au démarrage (quelques notes courtes, sans fichier à fournir).
// Pour en changer, il suffit de déposer un WAV du même nom dans assets/sounds/
// (move.wav, confirm.wav, back.wav, toggle.wav) : il remplace le son fabriqué.
enum class UiSound { Move, Confirm, Back, Toggle, Count };

class UiSounds {
public:
    UiSounds() = default;
    ~UiSounds() { if (stream_) SDL_DestroyAudioStream(stream_); }
    UiSounds(const UiSounds&) = delete;
    UiSounds& operator=(const UiSounds&) = delete;

    bool open(const std::string& soundsDir) {
        const SDL_AudioSpec spec{SDL_AUDIO_F32, 1, kRate};
        stream_ = SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &spec, nullptr, nullptr);
        if (!stream_) {
            SDL_Log("[sons] flux audio non ouvert : %s", SDL_GetError());
            return false;
        }
        SDL_SetAudioStreamGain(stream_, kGain);
        SDL_ResumeAudioStreamDevice(stream_);

        // Notes : (fréquence en Hz, durée en s). Montée = valider, descente = retour.
        const char* const names[] = {"move", "confirm", "back", "toggle"};
        const std::vector<Note> notes[] = {
            {{1760.0f, 0.025f}},                      // déplacement : petit tic aigu
            {{784.0f, 0.045f}, {1175.0f, 0.075f}},    // valider : sol puis ré, en montant
            {{1175.0f, 0.045f}, {784.0f, 0.075f}},    // retour : en descendant
            {{1319.0f, 0.04f}, {1760.0f, 0.06f}},     // favori, tri, changement de valeur
        };
        for (int i = 0; i < (int)UiSound::Count; ++i) {
            const std::string wav = soundsDir + names[i] + ".wav";
            if (!loadWav(wav, samples_[i])) synthesize(notes[i], samples_[i]);
        }
        SDL_Log("[sons] sons d'interface prêts");
        return true;
    }

    void setEnabled(bool on) { enabled_ = on; }

    // Joue un son. Le son précédent, s'il n'est pas fini, est coupé (pas d'empilement
    // quand on maintient une direction).
    void play(UiSound s) {
        if (!stream_ || !enabled_) return;
        const std::vector<float>& data = samples_[(int)s];
        SDL_ClearAudioStream(stream_);
        SDL_PutAudioStreamData(stream_, data.data(), (int)(data.size() * sizeof(float)));
    }

private:
    struct Note { float freq, seconds; };
    static constexpr int kRate = 48000;
    static constexpr float kGain = 0.22f;  // discret : le son du jeu reste au premier plan

    // Notes enchaînées. Chaque note : attaque de 3 ms puis décroissance exponentielle,
    // jusqu'à zéro à la fin (sans coupure nette : pas de clic).
    static void synthesize(const std::vector<Note>& notes, std::vector<float>& out) {
        out.clear();
        for (const Note& n : notes) {
            const int count = (int)(n.seconds * kRate);
            for (int i = 0; i < count; ++i) {
                const float t = (float)i / kRate;
                const float attack = std::min(1.0f, t / 0.003f);
                const float decay = std::exp(-5.0f * t / n.seconds) * (1.0f - (float)i / count);
                // Sinus + un peu d'harmonique 2 : son plus « boutonneux », moins sifflé
                const float w = 2.0f * 3.14159265f * n.freq * t;
                out.push_back(attack * decay * (0.8f * std::sin(w) + 0.2f * std::sin(2.0f * w)));
            }
        }
    }

    // WAV de remplacement, converti au format du flux (float, mono, 48 kHz).
    static bool loadWav(const std::string& file, std::vector<float>& out) {
        SDL_AudioSpec spec{};
        Uint8* data = nullptr;
        Uint32 length = 0;
        if (!SDL_LoadWAV(file.c_str(), &spec, &data, &length)) return false;  // absent : son fabriqué
        const SDL_AudioSpec target{SDL_AUDIO_F32, 1, kRate};
        Uint8* converted = nullptr;
        int convertedLength = 0;
        const bool ok = SDL_ConvertAudioSamples(&spec, data, (int)length, &target, &converted, &convertedLength);
        SDL_free(data);
        if (!ok) {
            SDL_Log("[sons] %s illisible : %s", file.c_str(), SDL_GetError());
            return false;
        }
        const float* f = reinterpret_cast<const float*>(converted);
        out.assign(f, f + convertedLength / sizeof(float));
        SDL_free(converted);
        SDL_Log("[sons] %s utilisé", file.c_str());
        return true;
    }

    SDL_AudioStream* stream_ = nullptr;
    std::vector<float> samples_[(int)UiSound::Count];
    bool enabled_ = true;
};
