// Scenes drawn in memory with a known disparity, for the judge's tests: a textured wall and a textured box in front.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "eyes.h"

namespace judge::synthetic {

// Detail at four sizes, from a seed, over a picture and the margin that a shift of the texture may reach: it is drawn
// at any sub-pixel position, so the same texture can be seen by two eyes at a known disparity.
class Texture {
public:
    Texture(std::uint32_t seed, int width, int height) : seed_(seed) {
        for (int octave = 0; octave < kOctaves; ++octave) {
            const int columns = (width + 2 * kMargin) / kCell[octave] + 3, rows = (height + 2 * kMargin) / kCell[octave] + 3;
            columns_[octave] = columns;
            lattice_[octave].resize(static_cast<std::size_t>(columns) * rows);
            for (int j = 0; j < rows; ++j) {
                for (int i = 0; i < columns; ++i) {
                    lattice_[octave][static_cast<std::size_t>(j) * columns + i] = Corner(i, j, octave);
                }
            }
        }
    }

    // Around 128, with a standard deviation near 28.
    double At(double x, double y) const {
        double value = 128;
        for (int octave = 0; octave < kOctaves; ++octave) {
            const double u = (x + kMargin) / kCell[octave], v = (y + kMargin) / kCell[octave];
            const int i = static_cast<int>(u), j = static_cast<int>(v);
            const double fx = u - i, fy = v - j;
            const double sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
            const float* at = &lattice_[octave][static_cast<std::size_t>(j) * columns_[octave] + i];
            const double top = at[0] * (1 - sx) + at[1] * sx;
            const double bottom = at[columns_[octave]] * (1 - sx) + at[columns_[octave] + 1] * sx;
            value += kAmplitude[octave] * (top * (1 - sy) + bottom * sy);
        }
        return value;
    }

private:
    static constexpr int kOctaves = 4, kMargin = 320;
    static constexpr int kCell[kOctaves] = {32, 16, 8, 4};
    static constexpr double kAmplitude[kOctaves] = {46, 36, 26, 16};

    float Corner(int x, int y, int octave) const {
        std::uint32_t h = static_cast<std::uint32_t>(x) * 374761393u + static_cast<std::uint32_t>(y) * 668265263u +
                          seed_ * 2246822519u + static_cast<std::uint32_t>(octave) * 3266489917u;
        h = (h ^ (h >> 13)) * 1274126177u;
        h ^= h >> 16;
        return static_cast<float>(h & 0xffff) / 32768.0f - 1.0f;
    }

    std::uint32_t seed_;
    int columns_[kOctaves]{};
    std::vector<float> lattice_[kOctaves];
};

struct Scene {
    int width = 1032, height = 1104;
    std::uint32_t seed = 1;
    double far_px = 6;       // disparity of the wall: left position minus right position
    double near_px = 36;     // and of the box in front of it
    double lens_px = 0;      // what the lenses add to every disparity
    double vertical_px = 0;  // how far the right picture lies below the left one
    double noise = 2;        // levels of noise in each picture
    std::uint32_t noise_seed = 0;
    double detail = 1;       // how much of the texture is there: 0 is a flat wall
};

inline std::uint8_t Level(double value) { return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, 255L)); }

inline Picture Render(const Scene& scene, bool right_eye) {
    const Texture wall(scene.seed * 2 + 1, scene.width, scene.height), box(scene.seed * 2 + 2, scene.width, scene.height);
    const double side = right_eye ? -1 : 1;
    const double far_half = (scene.far_px + scene.lens_px) / 2, near_half = (scene.near_px + scene.lens_px) / 2;
    const double left = 0.28 * scene.width, right = 0.58 * scene.width, top = 0.30 * scene.height, bottom = 0.72 * scene.height;
    // Noise that is flat between -a and a, with the standard deviation asked for: nothing here needs it to be normal.
    std::uint32_t state = (scene.seed * 131 + scene.noise_seed * 2 + (right_eye ? 1 : 0)) * 2654435761u | 1;
    const double amplitude = scene.noise * std::sqrt(3.0);
    const auto noise = [&] {
        state ^= state << 13, state ^= state >> 17, state ^= state << 5;
        return amplitude * ((state >> 8) / 8388608.0 - 1.0);
    };
    Picture picture{scene.width, scene.height, std::vector<std::uint8_t>(static_cast<std::size_t>(scene.width) * scene.height * 3)};
    std::uint8_t* out = picture.rgb.data();
    for (int y = 0; y < scene.height; ++y) {
        const double v = right_eye ? y - scene.vertical_px : y;
        for (int x = 0; x < scene.width; ++x) {
            const double box_x = x - side * near_half;
            const bool in_box = box_x >= left && box_x < right && v >= top && v < bottom;
            const double texture = in_box ? box.At(box_x, v) : wall.At(x - side * far_half, v);
            const std::uint8_t level = Level(128 + (texture - 128) * scene.detail + (scene.noise > 0 ? noise() : 0));
            *out++ = level, *out++ = level, *out++ = level;
        }
    }
    return picture;
}

inline Eyes MakeEyes(const Scene& scene) { return {Render(scene, false), Render(scene, true)}; }

inline Picture Solid(int width, int height, std::uint8_t level) {
    return {width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * height * 3, level)};
}

}  // namespace judge::synthetic
