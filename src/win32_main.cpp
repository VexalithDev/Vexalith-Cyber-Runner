#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

constexpr int W = 1120;
constexpr int H = 700;
constexpr float FOV = 460.0f;

struct AudioState {
    std::atomic<float> engine_freq{68.0f};
    std::atomic<float> sfx_freq{0.0f};
    std::atomic<float> sfx_env{0.0f};
    std::atomic<int>   sfx_type{0};
    float phase_eng = 0.0f;
    float phase_sfx = 0.0f;
    uint32_t rng = 0x12345678u;
};

struct Obstacle {
    float x, z, w, h;
    int kind;
    bool triggered = false;
};

struct Particle {
    float x, y, z, vx, vy, vz, life;
    uint8_t r, g, b;
};

static bool g_keys[256] = {};
static bool g_running = true;
static bool g_jump_pressed = false;
static bool g_reset_pressed = false;

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (msg == WM_DESTROY || msg == WM_CLOSE) { g_running = false; PostQuitMessage(0); return 0; }
    if (msg == WM_KEYDOWN) {
        if (wp < 256) g_keys[wp] = true;
        if (wp == VK_ESCAPE) { g_running = false; PostQuitMessage(0); }
        if (wp == VK_SPACE || wp == 'W' || wp == VK_UP) g_jump_pressed = true;
        if (wp == 'R') g_reset_pressed = true;
        return 0;
    }
    if (msg == WM_KEYUP) {
        if (wp < 256) g_keys[wp] = false;
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

inline void fill_rect(uint32_t* fb, int x, int y, int w, int h, uint32_t col) {
    int x0 = std::max(0, x), y0 = std::max(0, y);
    int x1 = std::min(W, x + w), y1 = std::min(H, y + h);
    for (int py = y0; py < y1; ++py) {
        uint32_t* row = fb + py * W;
        for (int px = x0; px < x1; ++px) row[px] = col;
    }
}

inline void draw_rect(uint32_t* fb, int x, int y, int w, int h, uint32_t col) {
    fill_rect(fb, x, y, w, 2, col);
    fill_rect(fb, x, y + h - 2, w, 2, col);
    fill_rect(fb, x, y, 2, h, col);
    fill_rect(fb, x + w - 2, y, 2, h, col);
}

void draw_line(uint32_t* fb, int x0, int y0, int x1, int y1, uint32_t col) {
    int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    while (true) {
        if (x0 >= 0 && x0 < W && y0 >= 0 && y0 < H) fb[y0 * W + x0] = col;
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void draw_char(uint32_t* fb, char c, int x, int y, int s, uint32_t col) {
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
    for (int col = 0; col < 5; ++col)
        for (int row = 0; row < 7; ++row)
            if (g[col] & (1 << row)) fill_rect(fb, x + col * s, y + row * s, s, s, col);
}

void draw_text(uint32_t* fb, const std::string& txt, int x, int y, int s, uint32_t col) {
    for (size_t i = 0; i < txt.size(); ++i) draw_char(fb, txt[i], x + static_cast<int>(i) * (6 * s), y, s, col);
}

inline uint32_t rgb(uint8_t r, uint8_t g, uint8_t b) {
    return (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) | b;
}

DWORD WINAPI AudioThread(LPVOID param) {
    auto* st = static_cast<AudioState*>(param);
    WAVEFORMATEX wfx{};
    wfx.wFormatTag = WAVE_FORMAT_PCM;
    wfx.nChannels = 1;
    wfx.nSamplesPerSec = 44100;
    wfx.wBitsPerSample = 16;
    wfx.nBlockAlign = 2;
    wfx.nAvgBytesPerSec = 88200;
    HWAVEOUT hwo = nullptr;
    if (waveOutOpen(&hwo, WAVE_MAPPER, &wfx, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) return 0;

    constexpr int BUF_N = 1024;
    int16_t bufs[2][BUF_N]{};
    WAVEHDR hdrs[2]{};
    for (int b = 0; b < 2; ++b) {
        hdrs[b].lpData = reinterpret_cast<LPSTR>(bufs[b]);
        hdrs[b].dwBufferLength = BUF_N * sizeof(int16_t);
        waveOutPrepareHeader(hwo, &hdrs[b], sizeof(WAVEHDR));
        waveOutWrite(hwo, &hdrs[b], sizeof(WAVEHDR));
    }
    int cur = 0;
    while (g_running) {
        if (hdrs[cur].dwFlags & WHDR_DONE) {
            float ef = st->engine_freq.load();
            float sf = st->sfx_freq.load();
            float se = st->sfx_env.load();
            int tp = st->sfx_type.load();
            for (int i = 0; i < BUF_N; ++i) {
                st->phase_eng += (2.0f * 3.14159265f * ef) / 44100.0f;
                if (st->phase_eng > 6.2831853f) st->phase_eng -= 6.2831853f;
                float eng = (std::sin(st->phase_eng) * 0.6f + std::sin(st->phase_eng * 2.0f) * 0.3f) * 0.07f;
                float sfx = 0.0f;
                if (se > 0.001f) {
                    st->phase_sfx += (2.0f * 3.14159265f * sf) / 44100.0f;
                    if (st->phase_sfx > 6.2831853f) st->phase_sfx -= 6.2831853f;
                    if (tp == 1) { sf += 1100.0f / 44100.0f; sfx = std::sin(st->phase_sfx) * se * 0.25f; }
                    else if (tp == 2) { sfx = (std::sin(st->phase_sfx) + 0.5f * std::sin(st->phase_sfx * 1.5f)) * se * 0.22f; }
                    else if (tp == 3) {
                        st->rng = st->rng * 1664525u + 1013904223u;
                        float n = (static_cast<float>(st->rng >> 16) / 32768.0f) - 1.0f;
                        sfx = (n * 0.7f + std::sin(st->phase_sfx) * 0.4f) * se * 0.35f;
                    }
                    se *= 0.99975f;
                }
                bufs[cur][i] = static_cast<int16_t>(std::clamp(eng + sfx, -0.95f, 0.95f) * 32767.0f);
            }
            st->sfx_freq.store(sf);
            st->sfx_env.store(se);
            waveOutWrite(hwo, &hdrs[cur], sizeof(WAVEHDR));
            cur ^= 1;
        } else {
            Sleep(4);
        }
    }
    waveOutClose(hwo);
    return 0;
}

int WINAPI WinMain(HINSTANCE hInst, HINSTANCE, LPSTR, int) {
    WNDCLASSA wc{};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.lpszClassName = "VexalithCyberRunnerWin";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassA(&wc);

    RECT wr{0, 0, W, H};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX, FALSE);
    HWND hwnd = CreateWindowA("VexalithCyberRunnerWin", "Vexalith Cyber-Runner 3D v1.0 [Native Win64 C++20]",
        (WS_OVERLAPPEDWINDOW & ~WS_THICKFRAME & ~WS_MAXIMIZEBOX) | WS_VISIBLE,
        CW_USEDEFAULT, CW_USEDEFAULT, wr.right - wr.left, wr.bottom - wr.top, nullptr, nullptr, hInst, nullptr);

    std::vector<uint32_t> fb(W * H, 0);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = W;
    bmi.bmiHeader.biHeight = -H;
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    AudioState audio;
    CreateThread(nullptr, 0, AudioThread, &audio, 0, nullptr);

    std::mt19937 rng(2026);
    std::uniform_int_distribution<int> lane_dist(-1, 1);
    std::uniform_int_distribution<int> kind_dist(0, 9);

    float px = 0.0f, vx = 0.0f, py = 0.0f, vy = 0.0f, roll = 0.0f, z_scroll = 0.0f, turbo_timer = 0.0f;
    int score = 0, high_score = 0, shield = 100, mult = 1;
    bool game_over = false;
    std::vector<Obstacle> obs;
    std::vector<Particle> parts;

    auto spawn_row = [&](float z_pos) {
        int l1 = lane_dist(rng);
        int k1 = kind_dist(rng);
        int type1 = (k1 < 6) ? 0 : ((k1 < 8) ? 1 : 2);
        obs.push_back({l1 * 9.0f, z_pos, 6.4f, (type1 == 0 ? 4.8f : 0.6f), type1, false});
        if ((rng() % 100) < 14) obs.push_back({lane_dist(rng) * 9.0f, z_pos + 18.0f, 3.4f, 2.4f, 3, false});
        if (score > 2200 && (rng() % 100) < 25) {
            int l2 = lane_dist(rng);
            if (l2 != l1) obs.push_back({l2 * 9.0f, z_pos, 6.4f, 4.8f, 0, false});
        }
    };

    auto reset_game = [&]() {
        px = vx = py = vy = roll = turbo_timer = 0.0f;
        score = 0; shield = 100; mult = 1; game_over = false;
        obs.clear(); parts.clear();
        for (int i = 0; i < 8; ++i) spawn_row(75.0f + i * 48.0f);
    };
    reset_game();

    auto proj = [&](float x, float y, float z, float& sx, float& sy, float& sc) -> bool {
        if (z <= 1.2f) return false;
        sc = FOV / z;
        sx = W * 0.5f + (x - px * 0.68f) * sc;
        sy = H * 0.54f - ((y - 5.5f) - py * 0.45f) * sc;
        return true;
    };

    auto add_burst = [&](float x, float y, float z, uint8_t r, uint8_t g, uint8_t b, int cnt) {
        std::uniform_real_distribution<float> d(-16.0f, 16.0f);
        for (int i = 0; i < cnt; ++i) parts.push_back({x, y, z, d(rng), std::abs(d(rng)) + 4.0f, d(rng), 0.45f, r, g, b});
    };

    LARGE_INTEGER freq, prev;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&prev);

    HDC hdc = GetDC(hwnd);
    while (g_running) {
        MSG msg;
        while (PeekMessageA(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }

        LARGE_INTEGER now;
        QueryPerformanceCounter(&now);
        float dt = std::min(static_cast<float>(now.QuadPart - prev.QuadPart) / static_cast<float>(freq.QuadPart), 0.05f);
        prev = now;

        if (g_reset_pressed) { g_reset_pressed = false; reset_game(); }
        if (g_jump_pressed) {
            g_jump_pressed = false;
            if (py <= 0.01f && !game_over) {
                vy = 26.0f;
                audio.sfx_type.store(1); audio.sfx_freq.store(360.0f); audio.sfx_env.store(1.0f);
            }
        }

        bool manual_boost = g_keys[VK_SHIFT];
        float speed = (turbo_timer > 0.0f ? 118.0f : (manual_boost ? 112.0f : 68.0f)) + std::min(score * 0.022f, 85.0f);

        if (!game_over) {
            float ax = 0.0f;
            if (g_keys['A'] || g_keys[VK_LEFT])  ax -= 620.0f;
            if (g_keys['D'] || g_keys[VK_RIGHT]) ax += 620.0f;
            vx = vx * 0.58f + ax * dt;
            px = std::clamp(px + vx * dt, -13.5f, 13.5f);
            roll = std::clamp(-vx * 0.014f, -0.75f, 0.75f);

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
                if (!o.triggered && o.z <= 14.8f && o.z >= 12.6f && std::abs(px - o.x) < (o.w * 0.36f + 0.8f)) {
                    o.triggered = true;
                    if (o.kind == 1 && py < 1.2f) {
                        turbo_timer = 1.1f; mult = std::min(mult + 1, 8); score += 150 * mult;
                        add_burst(px, 0.5f, 14.0f, 45, 225, 255, 18);
                        audio.sfx_type.store(2); audio.sfx_freq.store(740.0f); audio.sfx_env.store(1.0f);
                    } else if (o.kind == 2 && py < 1.2f) {
                        vy = 32.0f; score += 100 * mult;
                        add_burst(px, 0.5f, 14.0f, 52, 235, 165, 16);
                        audio.sfx_type.store(1); audio.sfx_freq.store(440.0f); audio.sfx_env.store(1.0f);
                    } else if (o.kind == 3 && py >= 1.8f) {
                        shield = std::min(100, shield + 20); score += 250 * mult;
                        add_burst(px, py + 1.0f, 14.0f, 250, 204, 21, 22);
                        audio.sfx_type.store(2); audio.sfx_freq.store(980.0f); audio.sfx_env.store(1.0f);
                    } else if (o.kind == 0 && py < o.h * 0.75f) {
                        shield -= 34; mult = 1; turbo_timer = 0.0f;
                        add_burst(px, py + 1.0f, 14.0f, 244, 63, 94, 26);
                        audio.sfx_type.store(3); audio.sfx_freq.store(110.0f); audio.sfx_env.store(1.0f);
                        if (shield <= 0) { shield = 0; game_over = true; high_score = std::max(high_score, score); }
                    }
                }
            }
            obs.erase(std::remove_if(obs.begin(), obs.end(), [](const Obstacle& o) { return o.z < -8.0f; }), obs.end());
            while (obs.size() < 9) {
                float far_z = obs.empty() ? 220.0f : obs.back().z;
                spawn_row(far_z + 48.0f);
            }
        }

        for (auto& pt : parts) { pt.x += pt.vx * dt; pt.y += pt.vy * dt; pt.z += pt.vz * dt; pt.life -= dt; }
        parts.erase(std::remove_if(parts.begin(), parts.end(), [](const Particle& p) { return p.life <= 0.0f; }), parts.end());

        std::fill(fb.begin(), fb.end(), rgb(10, 13, 24));
        int sun_cx = W / 2 - static_cast<int>(px * 4.0f);
        int sun_cy = static_cast<int>(H * 0.44f);
        for (int r = 110; r > 10; r -= 6) fill_rect(fb.data(), sun_cx - r, sun_cy - r / 2, r * 2, 4, rgb(235, static_cast<uint8_t>(55 + (110 - r)), 185));

        const float rails[] = {-15.0f, -4.5f, 4.5f, 15.0f};
        for (float rx : rails) {
            float x1, y1, s1, x2, y2, s2;
            if (proj(rx, 0.0f, 6.0f, x1, y1, s1) && proj(rx, 0.0f, 240.0f, x2, y2, s2))
                draw_line(fb.data(), static_cast<int>(x1), static_cast<int>(y1), static_cast<int>(x2), static_cast<int>(y2), rgb(45, 225, 255));
        }
        for (float gz = 16.0f - z_scroll; gz < 240.0f; gz += 16.0f) {
            float xl, yl, sl, xr, yr, sr;
            if (proj(-32.0f, 0.0f, gz, xl, yl, sl) && proj(32.0f, 0.0f, gz, xr, yr, sr)) {
                uint8_t sh = static_cast<uint8_t>(std::clamp(110.0f - gz * 0.35f, 22.0f, 110.0f));
                draw_line(fb.data(), static_cast<int>(xl), static_cast<int>(yl), static_cast<int>(xr), static_cast<int>(yr), rgb(25, sh, static_cast<uint8_t>(sh + 45)));
            }
        }

        for (int i = static_cast<int>(obs.size()) - 1; i >= 0; --i) {
            const auto& o = obs[i];
            float sx, sy, sc;
            if (!proj(o.x, 0.0f, o.z, sx, sy, sc)) continue;
            int bw = static_cast<int>(o.w * sc);
            int bh = std::max(4, static_cast<int>(o.h * sc));
            if (o.kind == 0) {
                fill_rect(fb.data(), static_cast<int>(sx) - bw / 2, static_cast<int>(sy) - bh, bw, bh, rgb(175, 28, 88));
                draw_rect(fb.data(), static_cast<int>(sx) - bw / 2, static_cast<int>(sy) - bh, bw, bh, rgb(255, 85, 165));
            } else if (o.kind == 1) fill_rect(fb.data(), static_cast<int>(sx) - bw / 2, static_cast<int>(sy) - bh, bw, bh, rgb(45, 225, 255));
            else if (o.kind == 2) fill_rect(fb.data(), static_cast<int>(sx) - bw / 2, static_cast<int>(sy) - bh, bw, bh, rgb(52, 235, 165));
            else {
                float osx, osy, osc;
                if (proj(o.x, 4.2f, o.z, osx, osy, osc)) {
                    int ro = std::max(5, static_cast<int>(1.6f * osc));
                    fill_rect(fb.data(), static_cast<int>(osx) - ro, static_cast<int>(osy) - ro, ro * 2, ro * 2, rgb(250, 204, 21));
                    draw_rect(fb.data(), static_cast<int>(osx) - ro, static_cast<int>(osy) - ro, ro * 2, ro * 2, rgb(255, 255, 255));
                }
            }
        }

        for (const auto& pt : parts) {
            float sx, sy, sc;
            if (proj(pt.x, pt.y, pt.z, sx, sy, sc))
                fill_rect(fb.data(), static_cast<int>(sx), static_cast<int>(sy), std::max(2, static_cast<int>(sc * 0.4f)), std::max(2, static_cast<int>(sc * 0.4f)), rgb(pt.r, pt.g, pt.b));
        }

        float bx, by, bsc;
        if (proj(px, py + 0.4f, 14.0f, bx, by, bsc)) {
            int cx = static_cast<int>(bx), cy = static_cast<int>(by), tilt = static_cast<int>(roll * 26.0f);
            fill_rect(fb.data(), cx - 22, cy - 16, 44, 18, rgb(225, 235, 250));
            fill_rect(fb.data(), cx - 56, cy - 8 - tilt, 34, 10, rgb(45, 225, 255));
            fill_rect(fb.data(), cx + 22, cy - 8 + tilt, 34, 10, rgb(45, 225, 255));
            fill_rect(fb.data(), cx - 16, cy - 12, 10, 10, rgb(235, 65, 195));
            fill_rect(fb.data(), cx + 6,  cy - 12, 10, 10, rgb(235, 65, 195));
        }

        fill_rect(fb.data(), 0, 0, W, 48, rgb(14, 18, 32));
        draw_text(fb.data(), "VEXALITH CYBER-RUNNER 3D", 20, 14, 3, rgb(45, 225, 255));
        draw_text(fb.data(), "SCORE: " + std::to_string(score) + "  X" + std::to_string(mult), 480, 14, 3, rgb(240, 245, 255));
        draw_text(fb.data(), "SHIELD: " + std::to_string(shield) + "%", 840, 14, 3, shield > 35 ? rgb(52, 235, 165) : rgb(244, 63, 94));
        draw_text(fb.data(), "A/D OR ARROWS: STEER   SPACE/W: JUMP   SHIFT: BOOST   ESC: QUIT", 20, H - 26, 2, rgb(145, 165, 195));

        if (game_over) {
            fill_rect(fb.data(), W / 2 - 240, H / 2 - 90, 480, 180, rgb(16, 21, 35));
            draw_rect(fb.data(), W / 2 - 240, H / 2 - 90, 480, 180, rgb(235, 65, 195));
            draw_text(fb.data(), "HOVERBIKE WRECKED", W / 2 - 155, H / 2 - 58, 3, rgb(244, 63, 94));
            draw_text(fb.data(), "SCORE: " + std::to_string(score) + "   BEST: " + std::to_string(high_score), W / 2 - 175, H / 2 - 6, 3, rgb(240, 245, 255));
            draw_text(fb.data(), "PRESS [R] TO LAUNCH AGAIN", W / 2 - 165, H / 2 + 44, 2, rgb(45, 225, 255));
        }

        StretchDIBits(hdc, 0, 0, W, H, 0, 0, W, H, fb.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
        Sleep(7);
    }
    ReleaseDC(hwnd, hdc);
    return 0;
}
