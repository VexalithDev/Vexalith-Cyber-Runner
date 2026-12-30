#include <SDL2/SDL.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <random>
#include <string>
#include <unistd.h>
#include <vector>

constexpr int W = 1120;
constexpr int H = 700;
constexpr float FOV = 460.0f;

// Real-time C++ Procedural Audio Synth State
struct AudioState {
    std::atomic<float> engine_freq{68.0f};
    std::atomic<float> sfx_freq{0.0f};
    std::atomic<float> sfx_env{0.0f};
    std::atomic<int>   sfx_type{0}; // 1=jump, 2=boost, 3=crash
    float phase_eng = 0.0f;
    float phase_sfx = 0.0f;
    uint32_t rng = 0x12345678u;
};

void audio_callback(void* userdata, Uint8* stream, int len) {
    auto* st = static_cast<AudioState*>(userdata);
    int16_t* out = reinterpret_cast<int16_t*>(stream);
    int samples = len / static_cast<int>(sizeof(int16_t));
    const float sr = 44100.0f;

    float ef = st->engine_freq.load(std::memory_order_relaxed);
    float sf = st->sfx_freq.load(std::memory_order_relaxed);
    float se = st->sfx_env.load(std::memory_order_relaxed);
    int   tp = st->sfx_type.load(std::memory_order_relaxed);

    for (int i = 0; i < samples; ++i) {
        st->phase_eng += (2.0f * 3.14159265f * ef) / sr;
        if (st->phase_eng > 6.2831853f) st->phase_eng -= 6.2831853f;
        float eng = (std::sin(st->phase_eng) * 0.6f + std::sin(st->phase_eng * 2.0f) * 0.3f) * 0.07f;

        float sfx = 0.0f;
        if (se > 0.001f) {
            st->phase_sfx += (2.0f * 3.14159265f * sf) / sr;
            if (st->phase_sfx > 6.2831853f) st->phase_sfx -= 6.2831853f;
            if (tp == 1) { // Jump sweep up
                sf += 1100.0f / sr;
                sfx = std::sin(st->phase_sfx) * se * 0.25f;
            } else if (tp == 2) { // Turbo boost chord
                sfx = (std::sin(st->phase_sfx) + 0.5f * std::sin(st->phase_sfx * 1.5f)) * se * 0.22f;
            } else if (tp == 3) { // Crash noise + sub
                st->rng = st->rng * 1664525u + 1013904223u;
                float n = (static_cast<float>(st->rng >> 16) / 32768.0f) - 1.0f;
                sfx = (n * 0.7f + std::sin(st->phase_sfx) * 0.4f) * se * 0.35f;
            }
            se *= 0.99975f;
        }
        float mix = std::clamp(eng + sfx, -0.95f, 0.95f);
        out[i] = static_cast<int16_t>(mix * 32767.0f);
    }
    st->sfx_freq.store(sf, std::memory_order_relaxed);
    st->sfx_env.store(se, std::memory_order_relaxed);
}

struct Obstacle {
    float x;     // -9.0, 0.0, +9.0
    float z;
    float w;
    float h;
    int   kind;  // 0 = plasma barrier, 1 = turbo pad, 2 = jump ramp, 3 = airborne shield orb
    bool  triggered = false;
};

struct Particle {
    float x, y, z, vx, vy, vz, life;
    uint8_t r, g, b;
};

// Minimal crisp 5x7 vector HUD font renderer (zero SDL_ttf dependency!)
void draw_digit_char(SDL_Renderer* ren, char c, int x, int y, int s) {
    uint8_t g[5] = {0,0,0,0,0};
    switch (c) {
        case '0': g[0]=0x3E;g[1]=0x51;g[2]=0x49;g[3]=0x45;g[4]=0x3E; break;
        case '1': g[0]=0x00;g[1]=0x42;g[2]=0x7F;g[3]=0x40;g[4]=0x00; break;
        case '2': g[0]=0x42;g[1]=0x61;g[2]=0x51;g[3]=0x49;g[4]=0x46; break;
        case '3': g[0]=0x21;g[1]=0x41;g[2]=0x45;g[3]=0x4B;g[4]=0x31; break;
        case '4': g[0]=0x18;g[1]=0x14;g[2]=0x12;g[3]=0x7F;g[4]=0x10; break;
        case '5': g[0]=0x27;g[1]=0x45;g[2]=0x45;g[3]=0x45;g[4]=0x39; break;
        case '6': g[0]=0x3C;g[1]=0x4A;g[2]=0x49;g[3]=0x49;g[4]=0x30; break;
        case '7': g[0]=0x01;g[1]=0x71;g[2]=0x09;g[3]=0x05;g[4]=0x03; break;
        case '8': g[0]=0x36;g[1]=0x49;g[2]=0x49;g[3]=0x49;g[4]=0x36; break;
        case '9': g[0]=0x06;g[1]=0x49;g[2]=0x49;g[3]=0x29;g[4]=0x1E; break;
        case 'A': g[0]=0x7E;g[1]=0x11;g[2]=0x11;g[3]=0x11;g[4]=0x7E; break;
        case 'B': g[0]=0x7F;g[1]=0x49;g[2]=0x49;g[3]=0x49;g[4]=0x36; break;
        case 'C': g[0]=0x3E;g[1]=0x41;g[2]=0x41;g[3]=0x41;g[4]=0x22; break;
        case 'D': g[0]=0x7F;g[1]=0x41;g[2]=0x41;g[3]=0x22;g[4]=0x1C; break;
        case 'E': g[0]=0x7F;g[1]=0x49;g[2]=0x49;g[3]=0x49;g[4]=0x41; break;
        case 'F': g[0]=0x7F;g[1]=0x09;g[2]=0x09;g[3]=0x09;g[4]=0x01; break;
        case 'G': g[0]=0x3E;g[1]=0x41;g[2]=0x49;g[3]=0x49;g[4]=0x7A; break;
        case 'H': g[0]=0x7F;g[1]=0x08;g[2]=0x08;g[3]=0x08;g[4]=0x7F; break;
        case 'I': g[0]=0x00;g[1]=0x41;g[2]=0x7F;g[3]=0x41;g[4]=0x00; break;
        case 'K': g[0]=0x7F;g[1]=0x08;g[2]=0x14;g[3]=0x22;g[4]=0x41; break;
        case 'L': g[0]=0x7F;g[1]=0x40;g[2]=0x40;g[3]=0x40;g[4]=0x40; break;
        case 'M': g[0]=0x7F;g[1]=0x02;g[2]=0x0C;g[3]=0x02;g[4]=0x7F; break;
        case 'N': g[0]=0x7F;g[1]=0x04;g[2]=0x08;g[3]=0x10;g[4]=0x7F; break;
        case 'O': g[0]=0x3E;g[1]=0x41;g[2]=0x41;g[3]=0x41;g[4]=0x3E; break;
        case 'P': g[0]=0x7F;g[1]=0x09;g[2]=0x09;g[3]=0x09;g[4]=0x06; break;
        case 'R': g[0]=0x7F;g[1]=0x09;g[2]=0x19;g[3]=0x29;g[4]=0x46; break;
        case 'S': g[0]=0x46;g[1]=0x49;g[2]=0x49;g[3]=0x49;g[4]=0x31; break;
        case 'T': g[0]=0x01;g[1]=0x01;g[2]=0x7F;g[3]=0x01;g[4]=0x01; break;
        case 'U': g[0]=0x3F;g[1]=0x40;g[2]=0x40;g[3]=0x40;g[4]=0x3F; break;
        case 'V': g[0]=0x1F;g[1]=0x20;g[2]=0x40;g[3]=0x20;g[4]=0x1F; break;
        case 'W': g[0]=0x3F;g[1]=0x40;g[2]=0x38;g[3]=0x40;g[4]=0x3F; break;
        case 'X': g[0]=0x63;g[1]=0x14;g[2]=0x08;g[3]=0x14;g[4]=0x63; break;
        case 'Y': g[0]=0x07;g[1]=0x08;g[2]=0x70;g[3]=0x08;g[4]=0x07; break;
        case 'Z': g[0]=0x61;g[1]=0x51;g[2]=0x49;g[3]=0x45;g[4]=0x43; break;
        case ':': g[0]=0x00;g[1]=0x36;g[2]=0x36;g[3]=0x00;g[4]=0x00; break;
        case '-': g[0]=0x08;g[1]=0x08;g[2]=0x08;g[3]=0x08;g[4]=0x08; break;
        case '%': g[0]=0x23;g[1]=0x13;g[2]=0x08;g[3]=0x64;g[4]=0x62; break;
        case '[': g[0]=0x00;g[1]=0x7F;g[2]=0x41;g[3]=0x41;g[4]=0x00; break;
        case ']': g[0]=0x00;g[1]=0x41;g[2]=0x41;g[3]=0x7F;g[4]=0x00; break;
        case '/': g[0]=0x20;g[1]=0x10;g[2]=0x08;g[3]=0x04;g[4]=0x02; break;
        default: return;
    }
    for (int col = 0; col < 5; ++col) {
        for (int row = 0; row < 7; ++row) {
            if (g[col] & (1 << row)) {
                SDL_Rect r{x + col * s, y + row * s, s, s};
                SDL_RenderFillRect(ren, &r);
            }
        }
    }
}

void draw_text(SDL_Renderer* ren, const std::string& txt, int x, int y, int s, uint8_t r, uint8_t g, uint8_t b) {
    SDL_SetRenderDrawColor(ren, r, g, b, 255);
    for (size_t i = 0; i < txt.size(); ++i) {
        draw_digit_char(ren, txt[i], x + static_cast<int>(i) * (6 * s), y, s);
    }
}

int main() {
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO) != 0) {
        std::fprintf(stderr, "SDL_Init error: %s\n", SDL_GetError());
        return 1;
    }

    SDL_Window* win = SDL_CreateWindow(
        "Vexalith Cyber-Runner 3D v1.0 [Native C++20]",
        SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, W, H, SDL_WINDOW_SHOWN
    );
    SDL_Renderer* ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);

    AudioState audio;
    SDL_AudioSpec want{}, have{};
    want.freq = 44100;
    want.format = AUDIO_S16SYS;
    want.channels = 1;
    want.samples = 512;
    want.callback = audio_callback;
    want.userdata = &audio;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(nullptr, 0, &want, &have, 0);
    if (dev != 0) SDL_PauseAudioDevice(dev, 0);

    std::mt19937 rng(2026);
    std::uniform_int_distribution<int> lane_dist(-1, 1);
    std::uniform_int_distribution<int> kind_dist(0, 9);

    float px = 0.0f, vx = 0.0f;
    float py = 0.0f, vy = 0.0f;
    float roll = 0.0f;
    float z_scroll = 0.0f;
    float turbo_timer = 0.0f;
    float flash_alpha = 0.0f;
    uint8_t flash_r = 45, flash_g = 225, flash_b = 255;

    int score = 0, high_score = 0, shield = 100, mult = 1;
    bool game_over = false;

    std::vector<Obstacle> obs;
    std::vector<Particle> parts;

    auto spawn_row = [&](float z_pos) {
        int l1 = lane_dist(rng);
        int k1 = kind_dist(rng);
        int type1 = (k1 < 6) ? 0 : ((k1 < 8) ? 1 : 2);
        obs.push_back({l1 * 9.0f, z_pos, 6.4f, (type1 == 0 ? 4.8f : 0.6f), type1, false});
        // Rare airborne Shield-Repair Orb (~14% chance, requires jumping to catch!)
        if ((rng() % 100) < 14) {
            int l_orb = lane_dist(rng);
            obs.push_back({l_orb * 9.0f, z_pos + 14.0f, 3.4f, 2.4f, 3, false});
        }

        // Second obstacle in higher speed
        if (score > 4500 && (rng() % 100) < 65) {
            int l2 = lane_dist(rng);
            if (l2 != l1) {
                obs.push_back({l2 * 9.0f, z_pos, 6.4f, 4.8f, 0, false});
            }
        }
    };

    auto reset_game = [&]() {
        px = vx = py = vy = roll = 0.0f;
        turbo_timer = flash_alpha = 0.0f;
        score = 0; shield = 100; mult = 1;
        game_over = false;
        obs.clear(); parts.clear();
        for (int i = 0; i < 8; ++i) spawn_row(75.0f + i * 48.0f);
    };
    reset_game();

    auto proj = [&](float x, float y, float z, float& sx, float& sy, float& sc) -> bool {
        if (z <= 1.2f) return false;
        sc = FOV / z;
        float dx = x - px * 0.68f;
        float dy = (y - 5.5f) - py * 0.45f;
        sx = W * 0.5f + dx * sc;
        sy = H * 0.54f - dy * sc;
        return true;
    };

    auto add_burst = [&](float x, float y, float z, uint8_t r, uint8_t g, uint8_t b, int cnt) {
        std::uniform_real_distribution<float> d(-16.0f, 16.0f);
        for (int i = 0; i < cnt; ++i) {
            parts.push_back({x, y, z, d(rng), std::abs(d(rng)) + 4.0f, d(rng), 0.45f, r, g, b});
        }
    };

    uint64_t prev_ticks = SDL_GetPerformanceCounter();
    const double freq = static_cast<double>(SDL_GetPerformanceFrequency());

    bool running = true;
    while (running) {
        uint64_t now = SDL_GetPerformanceCounter();
        float dt = std::min(static_cast<float>((now - prev_ticks) / freq), 0.05f);
        prev_ticks = now;

        SDL_Event ev;
        while (SDL_PollEvent(&ev)) {
            if (ev.type == SDL_QUIT) running = false;
            else if (ev.type == SDL_KEYDOWN) {
                if (ev.key.keysym.sym == SDLK_ESCAPE) running = false;
                else if (ev.key.keysym.sym == SDLK_r) reset_game();
                else if ((ev.key.keysym.sym == SDLK_SPACE || ev.key.keysym.sym == SDLK_w || ev.key.keysym.sym == SDLK_UP) && py <= 0.01f && !game_over) {
                    vy = 26.0f;
                    audio.sfx_type.store(1);
                    audio.sfx_freq.store(360.0f);
                    audio.sfx_env.store(1.0f);
                }
            }
        }

        const Uint8* keys = SDL_GetKeyboardState(nullptr);
        bool manual_boost = (keys[SDL_SCANCODE_LSHIFT] || keys[SDL_SCANCODE_RSHIFT]);
        float speed = (turbo_timer > 0.0f ? 118.0f : (manual_boost ? 112.0f : 68.0f)) + std::min(score * 0.022f, 85.0f);

        if (!game_over) {
            float ax = 0.0f;
            if (keys[SDL_SCANCODE_A] || keys[SDL_SCANCODE_LEFT])  ax -= 620.0f;
            if (keys[SDL_SCANCODE_D] || keys[SDL_SCANCODE_RIGHT]) ax += 620.0f;

            vx = vx * 0.58f + ax * dt;
            px = std::clamp(px + vx * dt, -13.5f, 13.5f);
            roll = std::clamp(-vx * 0.014f, -0.75f, 0.75f);

            // Vertical jump physics
            vy -= 68.0f * dt;
            py += vy * dt;
            if (py <= 0.0f) { py = 0.0f; vy = 0.0f; }

            turbo_timer = std::max(0.0f, turbo_timer - dt);
            float dz = speed * dt;
            z_scroll = std::fmod(z_scroll + dz, 16.0f);
            score += static_cast<int>(dz * 0.5f * mult);

            audio.engine_freq.store(55.0f + speed * 0.55f + py * 3.0f);

            for (auto& o : obs) {
                o.z -= dz;
                if (!o.triggered && o.z <= 15.5f && o.z >= 11.5f) {
                    if (std::abs(px - o.x) < (o.w * 0.36f + 0.8f)) {
                        o.triggered = true;
                        if (o.kind == 1 && py < 1.2f) { // Turbo pad
                            turbo_timer = 1.6f;
                            mult = std::min(mult + 1, 8);
                            score += 150 * mult;
                            flash_alpha = 70.0f; flash_r = 45; flash_g = 225; flash_b = 255;
                            add_burst(px, 0.5f, 14.0f, 45, 225, 255, 18);
                            audio.sfx_type.store(2); audio.sfx_freq.store(740.0f); audio.sfx_env.store(1.0f);
                        } else if (o.kind == 2 && py < 1.2f) { // Jump ramp
                            vy = 32.0f;
                            score += 100 * mult;
                            add_burst(px, 0.5f, 14.0f, 52, 235, 165, 16);
                            audio.sfx_type.store(1); audio.sfx_freq.store(440.0f); audio.sfx_env.store(1.0f);
                        } else if (o.kind == 3 && py >= 1.8f) { // Mid-air Shield Repair Orb (+20%)
                            shield = std::min(100, shield + 20);
                            score += 250 * mult;
                            flash_alpha = 65.0f; flash_r = 250; flash_g = 204; flash_b = 21;
                            add_burst(px, py + 1.0f, 14.0f, 250, 204, 21, 22);
                            audio.sfx_type.store(2); audio.sfx_freq.store(980.0f); audio.sfx_env.store(1.0f);
                        } else if (o.kind == 0 && py < o.h * 0.75f) { // Hit barrier
                            shield -= 34;
                            mult = 1;
                            turbo_timer = 0.0f;
                            flash_alpha = 140.0f; flash_r = 244; flash_g = 63; flash_b = 94;
                            add_burst(px, py + 1.0f, 14.0f, 244, 63, 94, 26);
                            audio.sfx_type.store(3); audio.sfx_freq.store(110.0f); audio.sfx_env.store(1.0f);
                            if (shield <= 0) {
                                shield = 0;
                                game_over = true;
                                high_score = std::max(high_score, score);
                            }
                        }
                    }
                }
            }

            obs.erase(std::remove_if(obs.begin(), obs.end(), [](const Obstacle& o) { return o.z < -8.0f; }), obs.end());
            while (obs.size() < 9) {
                float far_z = obs.empty() ? 220.0f : obs.back().z;
                spawn_row(far_z + 48.0f);
            }
        }

        for (auto& pt : parts) {
            pt.x += pt.vx * dt; pt.y += pt.vy * dt; pt.z += pt.vz * dt;
            pt.life -= dt;
        }
        parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Particle& p) { return p.life <= 0.0f; }), parts.end());

        // Render Deep Synthwave Sky & 3D Highway Grid
        SDL_SetRenderDrawColor(ren, 10, 13, 24, 255);
        SDL_RenderClear(ren);

        // Glowing Horizon Sun
        int sun_cx = W / 2 - static_cast<int>(px * 4.0f);
        int sun_cy = static_cast<int>(H * 0.44f);
        for (int r = 110; r > 10; r -= 6) {
            SDL_SetRenderDrawColor(ren, 235, static_cast<Uint8>(55 + (110 - r)), 185, 255);
            SDL_Rect band{sun_cx - r, sun_cy - r / 2, r * 2, 4};
            SDL_RenderFillRect(ren, &band);
        }

        // 3D Longitudinal Highway Rails
        const float rails[] = {-15.0f, -4.5f, 4.5f, 15.0f};
        for (float rx : rails) {
            float x1, y1, s1, x2, y2, s2;
            if (proj(rx, 0.0f, 6.0f, x1, y1, s1) && proj(rx, 0.0f, 240.0f, x2, y2, s2)) {
                SDL_SetRenderDrawColor(ren, 45, 225, 255, 255);
                SDL_RenderDrawLine(ren, static_cast<int>(x1), static_cast<int>(y1), static_cast<int>(x2), static_cast<int>(y2));
            }
        }

        // Transverse 3D Grid Lines
        for (float gz = 16.0f - z_scroll; gz < 240.0f; gz += 16.0f) {
            float xl, yl, sl, xr, yr, sr;
            if (proj(-32.0f, 0.0f, gz, xl, yl, sl) && proj(32.0f, 0.0f, gz, xr, yr, sr)) {
                Uint8 shade = static_cast<Uint8>(std::clamp(110.0f - gz * 0.35f, 22.0f, 110.0f));
                SDL_SetRenderDrawColor(ren, 25, shade, static_cast<Uint8>(shade + 45), 255);
                SDL_RenderDrawLine(ren, static_cast<int>(xl), static_cast<int>(yl), static_cast<int>(xr), static_cast<int>(yr));
            }
        }

        // Render Obstacles (Back -> Front)
        for (int i = static_cast<int>(obs.size()) - 1; i >= 0; --i) {
            const auto& o = obs[i];
            float sx, sy, sc;
            if (!proj(o.x, 0.0f, o.z, sx, sy, sc)) continue;
            int bw = static_cast<int>(o.w * sc);
            int bh = std::max(4, static_cast<int>(o.h * sc));
            SDL_Rect box{static_cast<int>(sx) - bw / 2, static_cast<int>(sy) - bh, bw, bh};
            if (o.kind == 0) {
                SDL_SetRenderDrawColor(ren, 175, 28, 88, 255);
                SDL_RenderFillRect(ren, &box);
                SDL_SetRenderDrawColor(ren, 255, 85, 165, 255);
                SDL_RenderDrawRect(ren, &box);
            } else if (o.kind == 1 && py < 1.2f) {
                SDL_SetRenderDrawColor(ren, 45, 225, 255, 255);
                SDL_RenderFillRect(ren, &box);
            } else if (o.kind == 2) {
                SDL_SetRenderDrawColor(ren, 52, 235, 165, 255);
                SDL_RenderFillRect(ren, &box);
            } else {
                // Floating Golden Shield-Repair Orb suspended above the track
                float osx, osy, osc;
                if (proj(o.x, 4.2f, o.z, osx, osy, osc)) {
                    int r_orb = std::max(5, static_cast<int>(1.6f * osc));
                    SDL_Rect orb{static_cast<int>(osx) - r_orb, static_cast<int>(osy) - r_orb, r_orb * 2, r_orb * 2};
                    SDL_SetRenderDrawColor(ren, 250, 204, 21, 255);
                    SDL_RenderFillRect(ren, &orb);
                    SDL_SetRenderDrawColor(ren, 255, 255, 255, 255);
                    SDL_RenderDrawRect(ren, &orb);
                }
            }
        }

        // Particles
        for (const auto& pt : parts) {
            float sx, sy, sc;
            if (proj(pt.x, pt.y, pt.z, sx, sy, sc)) {
                SDL_SetRenderDrawColor(ren, pt.r, pt.g, pt.b, 255);
                int sz = std::max(2, static_cast<int>(sc * 0.4f));
                SDL_Rect pr{static_cast<int>(sx), static_cast<int>(sy), sz, sz};
                SDL_RenderFillRect(ren, &pr);
            }
        }

        // Player 3D Cyber-Hoverbike
        float bx, by, bsc;
        if (proj(px, py + 0.4f, 14.0f, bx, by, bsc)) {
            int cx = static_cast<int>(bx);
            int cy = static_cast<int>(by);
            int tilt = static_cast<int>(roll * 26.0f);
            // Shadow on highway below bike
            float shx, shy, shsc;
            if (proj(px, 0.02f, 14.0f, shx, shy, shsc)) {
                SDL_SetRenderDrawColor(ren, 15, 22, 38, 255);
                SDL_Rect sh{static_cast<int>(shx) - 34, static_cast<int>(shy) - 4, 68, 8};
                SDL_RenderFillRect(ren, &sh);
            }
            // Sleek twin-nacelle hoverbike hull
            SDL_SetRenderDrawColor(ren, 225, 235, 250, 255);
            SDL_Rect body{cx - 22, cy - 16, 44, 18};
            SDL_RenderFillRect(ren, &body);
            SDL_SetRenderDrawColor(ren, 45, 225, 255, 255);
            SDL_Rect wingL{cx - 56, cy - 8 - tilt, 34, 10};
            SDL_Rect wingR{cx + 22, cy - 8 + tilt, 34, 10};
            SDL_RenderFillRect(ren, &wingL);
            SDL_RenderFillRect(ren, &wingR);
            // Twin neon plasma thrusters
            SDL_SetRenderDrawColor(ren, 235, 65, 195, 255);
            SDL_Rect thrL{cx - 16, cy - 12, 10, 10};
            SDL_Rect thrR{cx + 6,  cy - 12, 10, 10};
            SDL_RenderFillRect(ren, &thrL);
            SDL_RenderFillRect(ren, &thrR);
        }

        if (flash_alpha > 0.0f) {
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
            SDL_SetRenderDrawColor(ren, flash_r, flash_g, flash_b, static_cast<Uint8>(flash_alpha));
            SDL_Rect full{0, 0, W, H};
            SDL_RenderFillRect(ren, &full);
            SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
            flash_alpha = std::max(0.0f, flash_alpha - 260.0f * dt);
        }

        // Top HUD Bar
        SDL_SetRenderDrawColor(ren, 14, 18, 32, 255);
        SDL_Rect topbar{0, 0, W, 48};
        SDL_RenderFillRect(ren, &topbar);
        draw_text(ren, "VEXALITH CYBER-RUNNER 3D", 20, 14, 3, 45, 225, 255);
        draw_text(ren, "SCORE: " + std::to_string(score) + "  X" + std::to_string(mult), 480, 14, 3, 240, 245, 255);
        draw_text(ren, "SHIELD: " + std::to_string(shield) + "%", 840, 14, 3,
                  shield > 35 ? 52 : 244, shield > 35 ? 235 : 63, shield > 35 ? 165 : 94);
        draw_text(ren, "A/D OR ARROWS: STEER   SPACE/W: JUMP   SHIFT: BOOST   ESC: QUIT", 20, H - 26, 2, 145, 165, 195);

        if (game_over) {
            SDL_Rect modal{W / 2 - 240, H / 2 - 90, 480, 180};
            SDL_SetRenderDrawColor(ren, 16, 21, 35, 255);
            SDL_RenderFillRect(ren, &modal);
            SDL_SetRenderDrawColor(ren, 235, 65, 195, 255);
            SDL_RenderDrawRect(ren, &modal);
            draw_text(ren, "HOVERBIKE WRECKED", W / 2 - 155, H / 2 - 58, 3, 244, 63, 94);
            draw_text(ren, "SCORE: " + std::to_string(score) + "   BEST: " + std::to_string(high_score), W / 2 - 175, H / 2 - 6, 3, 240, 245, 255);
            draw_text(ren, "PRESS [R] TO LAUNCH AGAIN", W / 2 - 165, H / 2 + 44, 2, 45, 225, 255);
        }

        SDL_RenderPresent(ren);
    }

    if (dev != 0) SDL_CloseAudioDevice(dev);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    _exit(0);
}
