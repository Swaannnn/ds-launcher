#pragma once
#include <SDL3/SDL.h>
#include <SDL3_image/SDL_image.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "libretro.h"

// Reçoit les images du cœur et les dessine dans la fenêtre, centrées et à l'échelle.
//
// L'image de la DS est minuscule (256 × 384 pour les deux écrans) : on l'agrandit pour
// remplir l'écran, quelle que soit sa résolution (1080p, 1440p, 4K...), avec des pixels
// nets : mode « pixel art » de SDL 3.4. Chaque pixel DS reste un carré franc, et seul son
// bord est adouci d'un pixel d'écran quand l'agrandissement n'est pas entier (×3,75 par
// exemple). Sans cela, certains pixels feraient 3 pixels d'écran et d'autres 4 : l'image
// paraîtrait irrégulière, surtout en mouvement.
//
// Rotation : certaines dispositions (« Paysage ») demandent au launcher de faire tourner
// l'image du cœur d'un quart de tour. La texture reste dans le sens du cœur ; seul le dessin
// est tourné. Tout ce que la classe expose (frameWidth, frameHeight, dst, miniature) décrit
// l'image **telle qu'elle est affichée**, donc tournée : la souris, le curseur et la zone
// tactile n'ont pas à connaître la rotation.
class VideoOutput {
public:
    explicit VideoOutput(SDL_Renderer* r) : renderer_(r) {}
    ~VideoOutput() { if (texture_) SDL_DestroyTexture(texture_); }
    VideoOutput(const VideoOutput&) = delete;
    VideoOutput& operator=(const VideoOutput&) = delete;

    void upload(const void* data, unsigned w, unsigned h, size_t pitch, retro_pixel_format fmt) {
        if (!data) return;  // image dupliquée : on garde la texture actuelle
        SDL_PixelFormat f = toSdl(fmt);
        if (!texture_ || (int)w != texW_ || (int)h != texH_ || f != texFormat_) {
            // La taille change quand on change la disposition des écrans : on recrée.
            if (texture_) SDL_DestroyTexture(texture_);
            texture_ = SDL_CreateTexture(renderer_, f, SDL_TEXTUREACCESS_STREAMING, (int)w, (int)h);
            texW_ = (int)w; texH_ = (int)h; texFormat_ = f;
            applyScaleMode();
            lastOutW_ = 0;
        }
        SDL_UpdateTexture(texture_, nullptr, data, (int)pitch);  // le pitch est respecté ici

        // Copie compacte (sans le pitch) de la dernière image : sert de miniature aux save states.
        const size_t rowBytes = (size_t)w * SDL_BYTESPERPIXEL(f);
        lastFrame_.resize(rowBytes * h);
        for (unsigned y = 0; y < h; ++y)
            std::memcpy(lastFrame_.data() + y * rowBytes, static_cast<const uint8_t*>(data) + y * pitch, rowBytes);
    }

    // Quarts de tour dans le sens inverse des aiguilles d'une montre (0 à 3), voir LibretroCore::rotation.
    void setRotation(unsigned quarterTurns) {
        quarterTurns %= 4;
        if (quarterTurns == rotation_) return;
        rotation_ = quarterTurns;
        lastOutW_ = 0;  // nouveau log de la taille affichée
    }

    // Enregistre la dernière image reçue en PNG, tournée comme à l'écran.
    // Renvoie false s'il n'y en a pas encore.
    bool savePng(const std::string& file) const {
        if (lastFrame_.empty()) return false;
        SDL_Surface* frame = SDL_CreateSurfaceFrom(texW_, texH_, texFormat_, const_cast<uint8_t*>(lastFrame_.data()),
                                                   texW_ * SDL_BYTESPERPIXEL(texFormat_));
        if (!frame) return false;
        SDL_Surface* rgb = SDL_ConvertSurface(frame, SDL_PIXELFORMAT_RGB24);  // le PNG n'a pas besoin du X
        SDL_DestroySurface(frame);
        if (!rgb) return false;
        for (unsigned i = 0; i < rotation_ && rgb; ++i) {  // un quart de tour à la fois
            SDL_Surface* turned = rotateLeft(rgb);
            SDL_DestroySurface(rgb);
            rgb = turned;
        }
        if (!rgb) return false;
        const bool ok = IMG_SavePNG(rgb, file.c_str());
        SDL_DestroySurface(rgb);
        if (!ok) SDL_Log("[video] miniature non enregistrée : %s", SDL_GetError());
        return ok;
    }

    // Calcule le rectangle d'affichage avec la taille réelle de la fenêtre, puis dessine.
    void render() {
        if (!texture_) return;
        int outW = 0, outH = 0;
        SDL_GetCurrentRenderOutputSize(renderer_, &outW, &outH);
        // Le plus grand agrandissement qui tient dans la fenêtre, proportions conservées
        const int w = frameWidth(), h = frameHeight();  // taille affichée (tournée)
        const float scale = std::min((float)outW / w, (float)outH / h);
        dst_.w = std::round(w * scale);
        dst_.h = std::round(h * scale);
        dst_.x = std::floor((outW - dst_.w) / 2.0f);  // positions entières : pas de demi-pixel
        dst_.y = std::floor((outH - dst_.h) / 2.0f);
        if (outW != lastOutW_ || outH != lastOutH_) {
            lastOutW_ = outW; lastOutH_ = outH;
            SDL_Log("[vidéo] image %d x %d%s affichée en %.0f x %.0f (×%.2f) dans %d x %d", texW_, texH_,
                    rotation_ ? " tournée" : "", dst_.w, dst_.h, scale, outW, outH);
        }
        if (rotation_ == 0) {
            SDL_RenderTexture(renderer_, texture_, nullptr, &dst_);
            return;
        }
        // SDL tourne autour du centre du rectangle donné, dans le sens des aiguilles d'une
        // montre : on lui donne le rectangle de l'image non tournée, centré au même endroit.
        SDL_FRect r{0.0f, 0.0f, texW_ * scale, texH_ * scale};
        r.x = dst_.x + (dst_.w - r.w) / 2.0f;
        r.y = dst_.y + (dst_.h - r.h) / 2.0f;
        SDL_RenderTextureRotated(renderer_, texture_, nullptr, &r, -90.0 * rotation_, nullptr, SDL_FLIP_NONE);
    }

    // Rectangle de l'image affichée (tournée) dans la fenêtre, et sa taille en pixels DS
    const SDL_FRect& dst() const { return dst_; }
    int frameWidth() const { return rotation_ % 2 ? texH_ : texW_; }
    int frameHeight() const { return rotation_ % 2 ? texW_ : texH_; }

private:
    void applyScaleMode() {
        if (!texture_) return;
        if (!SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_PIXELART)) {
            // Moteur de rendu sans mode « pixel art » : pixels nets simples
            SDL_Log("[vidéo] mode « pixel art » refusé (%s) : pixels nets simples", SDL_GetError());
            SDL_SetTextureScaleMode(texture_, SDL_SCALEMODE_NEAREST);
        }
    }

    // Copie tournée d'un quart de tour vers la gauche (sens inverse des aiguilles d'une montre) :
    // la colonne de droite devient la ligne du haut.
    static SDL_Surface* rotateLeft(SDL_Surface* src) {
        SDL_Surface* dst = SDL_CreateSurface(src->h, src->w, src->format);
        if (!dst) return nullptr;
        const int bpp = SDL_BYTESPERPIXEL(src->format);
        for (int y = 0; y < src->h; ++y) {
            const uint8_t* in = static_cast<const uint8_t*>(src->pixels) + y * src->pitch;
            for (int x = 0; x < src->w; ++x)  // (x, y) va en (y, largeur - 1 - x)
                std::memcpy(static_cast<uint8_t*>(dst->pixels) + (src->w - 1 - x) * dst->pitch + y * bpp, in + x * bpp,
                            bpp);
        }
        return dst;
    }

    static SDL_PixelFormat toSdl(retro_pixel_format f) {
        switch (f) {
        case RETRO_PIXEL_FORMAT_XRGB8888: return SDL_PIXELFORMAT_XRGB8888;
        case RETRO_PIXEL_FORMAT_RGB565:   return SDL_PIXELFORMAT_RGB565;
        default:                          return SDL_PIXELFORMAT_XRGB1555;
        }
    }

    SDL_Renderer* renderer_;
    SDL_Texture* texture_ = nullptr;
    int texW_ = 0, texH_ = 0;
    SDL_PixelFormat texFormat_ = SDL_PIXELFORMAT_UNKNOWN;
    SDL_FRect dst_{};
    int lastOutW_ = 0, lastOutH_ = 0;  // taille de fenêtre du dernier log
    std::vector<uint8_t> lastFrame_;  // pixels de la dernière image, au format texFormat_
    unsigned rotation_ = 0;           // quarts de tour, sens inverse des aiguilles d'une montre
};
