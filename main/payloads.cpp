#include "config.h"
#include "payloads.h"
#include "state.h"

#include <cmath>
#include <cstdint>
#include <mmsystem.h>
#include <vector>

// =============================================
// Áudio
// =============================================

static const double kPi = 3.14159265358979323846;

// Primeira sequência de áudio
void AS1(int nSamplesPerSec, int nSampleCount, PSHORT psSamples) {
    (void)nSamplesPerSec;
    for (INT t = 0; t < nSampleCount * 2; t++) {
        BYTE bFreq = (BYTE)(t * ((t >> 7) | (t >> 12)));
        ((BYTE*)psSamples)[t] = bFreq;
    }
}

// Segunda sequência de áudio
void AS2(int nSamplesPerSec, int nSampleCount, PSHORT psSamples) {
    (void)nSamplesPerSec;
    for (INT t = 0; t < nSampleCount * 2; t++) {
        BYTE bFreq = (BYTE)((unsigned long long)((t / 3.0) * ((t >> 4) | (t >> 8))));
        ((BYTE*)psSamples)[t] = bFreq;
    }
}

// Terceira sequência de áudio
void AS3(int nSamplesPerSec, int nSampleCount, PSHORT psSamples) {
    (void)nSamplesPerSec;
    for (INT t = 0; t < nSampleCount * 2; t++) {
        double dt = (double)t;
        double period = 11025.0 / (1.0 + dt / 55125.0);
        double p = std::fmod(dt, period);
        double val = 128.0 + 127.0 * std::sin(
            (2.0 * kPi / 11025.0) * p * (8000.0 * p / period) * (1.0 - p / (1.5 * period)));

        // Trava o valor entre 0 e 255 pra caber em 8 bits
        if (val < 0.0) val = 0.0;
        if (val > 255.0) val = 255.0;
        BYTE bFreq = (BYTE)val;
        ((BYTE*)psSamples)[t] = bFreq;
    }
}

// Quarta sequência de áudio
void AS4(int nSamplesPerSec, int nSampleCount, PSHORT psSamples) {
    (void)nSamplesPerSec;
    for (INT t = 0; t < nSampleCount * 2; t++) {
        BYTE bFreq = (BYTE)((t >> 4) ^ (t * (t >> 11)));
        ((BYTE*)psSamples)[t] = bFreq;
    }
}

typedef void (*AudioSeqFn)(int, int, PSHORT);

// Gera e toca uma sequência pelo waveOut
static void playSequence(int sr, int seconds, AudioSeqFn fn) {
    if (!g_r.load(std::memory_order_relaxed))
        return;

    // Aloca o buffer e preenche os samples
    int nSampleCount = (sr * seconds) / 2;
    std::vector<SHORT> buf((size_t)nSampleCount);
    fn(sr, nSampleCount, buf.data());

    // Configura o formato PCM 8-bit mono
    WAVEFORMATEX w = {};
    w.wFormatTag = WAVE_FORMAT_PCM;
    w.nChannels = 1;
    w.nSamplesPerSec = sr;
    w.wBitsPerSample = 8;
    w.nBlockAlign = 1;
    w.nAvgBytesPerSec = sr;

    HWAVEOUT o = NULL;
    if (waveOutOpen(&o, WAVE_MAPPER, &w, 0, 0, CALLBACK_NULL) != MMSYSERR_NOERROR) {
        return;
    }

    WAVEHDR h = {};
    h.lpData = reinterpret_cast<LPSTR>(buf.data());
    h.dwBufferLength = (DWORD)(nSampleCount * 2);

    // Manda tocar e fica esperando terminar ou o kill switch desligar tudo
    if (waveOutPrepareHeader(o, &h, sizeof(h)) == MMSYSERR_NOERROR) {
        if (waveOutWrite(o, &h, sizeof(h)) == MMSYSERR_NOERROR) {
            while (!(h.dwFlags & WHDR_DONE)) {
                if (!g_r.load(std::memory_order_relaxed)) {
                    waveOutReset(o);
                    break;
                }
                Sleep(20);
            }
        }
        waveOutUnprepareHeader(o, &h, sizeof(h));
    }

    // Limpa os baguio do áudio
    waveOutReset(o);
    waveOutClose(o);
}

// Thread de áudio: roda as 4 sequências de 30s uma atrás da outra
DWORD WINAPI aT(LPVOID) {
    playSequence(BBSR, 30, AS1);
    playSequence(BBSR, 30, AS2);
    playSequence(BBSR * 2, 30, AS3);
    playSequence(16000, 30, AS4);

    return 0;
}

// =============================================
// Efeitos visuais
// =============================================

static uint32_t g_rng = 0x12345678u;
static HBRUSH g_rb[8] = {};

// Gerador rápido de número aleatório
static inline uint32_t fastRand() {
    uint32_t x = g_rng;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    g_rng = x;
    return x;
}

// Converte o ângulo de matiz pra cor RGB arco-íris
static COLORREF rb(float h) {
    float c = 1.0f;
    float x = 1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f);

    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;

    if (h < 60.0f)
        r = c, g = x;
    else if (h < 120.0f)
        r = x, g = c;
    else if (h < 180.0f)
        g = c, b = x;
    else if (h < 240.0f)
        g = x, b = c;
    else if (h < 300.0f)
        r = x, b = c;
    else
        r = c, b = x;

    return RGB((BYTE)(r * 255.0f), (BYTE)(g * 255.0f), (BYTE)(b * 255.0f));
}

// Cria um brush com padrão arco-íris pra pintar rápido
static HBRUSH createRainbowBrush(HDC refDc, int phase) {
    const int pw = 256;
    const int ph = 256;

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = pw;
    bi.bmiHeader.biHeight = -ph;
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* p = NULL;
    HBITMAP b = CreateDIBSection(refDc, &bi, DIB_RGB_COLORS, &p, NULL, 0);
    if (!b || !p) {
        if (b) DeleteObject(b);
        return NULL;
    }

    DWORD* px = (DWORD*)p;
    float base = phase * 45.0f;

    for (int y = 0; y < ph; ++y) {
        float yOff = base + y * 1.4f;
        for (int x = 0; x < pw; ++x) {
            float h = fmodf(yOff + x * 1.4f, 360.0f);
            px[y * pw + x] = rb(h);
        }
    }

    HBRUSH br = CreatePatternBrush(b);
    DeleteObject(b);

    return br;
}

// Pega o brush arco-íris do cache (ou cria se não tiver ainda)
static HBRUSH getRainbowBrush(HDC refDc, int t) {
    int idx = ((t % 8) + 8) % 8;
    if (!g_rb[idx]) {
        g_rb[idx] = createRainbowBrush(refDc, idx);
    }
    return g_rb[idx];
}

// Desenha ícones de erro aleatórios na tela
static void dRE(HDC d, const MI& m, DWORD e) {
    static const int ix = GetSystemMetrics(SM_CXICON) / 2;
    static const int iy = GetSystemMetrics(SM_CYICON) / 2;
    static HICON errIcon = LoadIconA(NULL, IDI_ERROR);

    if (!errIcon)
        return;

    int n = 1 + (int)(e / 1000);
    if (n > 50)
        n = 50;

    int mx = m.w - ix;
    int my = m.h - iy;
    if (mx <= 0 || my <= 0)
        return;

    for (int i = 0; i < n; ++i) {
        int x = (int)(fastRand() % (uint32_t)mx);
        int y = (int)(fastRand() % (uint32_t)my);
        DrawIcon(d, x, y, errIcon);
    }
}

// Inicializa a semente aleatória dos efeitos
void initFX() {
    g_rng = (uint32_t)GetTickCount() | 1u;
}

// Limpa os brushes arco-íris da memória
void cleanupFX() {
    for (int i = 0; i < 8; ++i) {
        if (g_rb[i]) {
            DeleteObject(g_rb[i]);
            g_rb[i] = NULL;
        }
    }
}

// FX1
void FX1(HDC ds, HDC dt, HDC dw, DWORD e) {
    (void)dw;
    if (g_m.empty())
        return;

    HBRUSH b = getRainbowBrush(ds, (int)(e / FDMS));

    for (size_t i = 0; i < g_m.size(); ++i) {
        const MI& m = g_m[i];
        if (m.w <= 0 || m.h <= 0)
            continue;

        BitBlt(dt, 0, 0, m.w, m.h, ds, m.x, m.y, SRCCOPY);

        int sx = (int)(fastRand() % 21) - 10;
        int sy = (int)(fastRand() % 21) - 10;
        BitBlt(dt, sx, sy, m.w, m.h, dt, 0, 0, SRCCOPY);

        if (b) {
            HBRUSH o = (HBRUSH)SelectObject(dt, b);
            PatBlt(dt, 0, 0, m.w, m.h, PATINVERT);
            SelectObject(dt, o);
        }

        for (int j = 0; j < 12; ++j) {
            int y = (int)(fastRand() % (uint32_t)m.h);
            int h = 1 + (int)(fastRand() % 20);
            if (y + h > m.h)
                h = m.h - y;

            int o = (int)(fastRand() % 101) - 50;
            BitBlt(dt, o, y, m.w, h, dt, 0, y, SRCCOPY);
        }

        dRE(dt, m, e);

        BitBlt(ds, m.x, m.y, m.w, m.h, dt, 0, 0, SRCCOPY);
    }
}

// FX2
void FX2(HDC ds, HDC dt, HDC dw, DWORD e) {
    if (g_m.empty())
        return;

    int n = 45 + (int)(e / 120);
    if (n > 90)
        n = 90;

    for (size_t i = 0; i < g_m.size(); ++i) {
        const MI& m = g_m[i];
        if (m.w <= 0 || m.h <= 0)
            continue;

        BitBlt(dt, 0, 0, m.w, m.h, ds, m.x, m.y, SRCCOPY);
        BitBlt(dw, 0, 0, m.w, m.h, dt, 0, 0, SRCCOPY);

        for (int j = 0; j < n; ++j) {
            int w;
            int h;
            int ox;
            int oy;
            int t = (int)(fastRand() % 100);

            if (t < 45) {
                w = 20 + (int)(fastRand() % (uint32_t)(m.w / 2 + 1));
                h = 2 + (int)(fastRand() % 35);
                ox = (int)(fastRand() % 401) - 200;
                oy = (int)(fastRand() % 41) - 20;
            } else if (t < 80) {
                w = 40 + (int)(fastRand() % (uint32_t)(m.w / 2 + 1));
                h = 20 + (int)(fastRand() % (uint32_t)(m.h / 3 + 1));
                ox = (int)(fastRand() % 601) - 300;
                oy = (int)(fastRand() % 301) - 150;
            } else {
                w = 4 + (int)(fastRand() % 80);
                h = 4 + (int)(fastRand() % 80);
                ox = (int)(fastRand() % 501) - 250;
                oy = (int)(fastRand() % 501) - 250;
            }

            if (w > m.w) w = m.w;
            if (h > m.h) h = m.h;

            int x = (int)(fastRand() % (uint32_t)(m.w - w + 1));
            int y = (int)(fastRand() % (uint32_t)(m.h - h + 1));

            int sx = x + ox;
            int sy = y + oy;
            if (sx < 0) sx = 0;
            if (sy < 0) sy = 0;
            if (sx + w > m.w) sx = m.w - w;
            if (sy + h > m.h) sy = m.h - h;

            BitBlt(
                dw,
                x,
                y,
                w,
                h,
                dt,
                sx,
                sy,
                (fastRand() % 9 == 0) ? NOTSRCCOPY : SRCCOPY
            );
        }

        for (int j = 0; j < 8; ++j) {
            int y = (int)(fastRand() % (uint32_t)m.h);
            int h = 1 + (int)(fastRand() % 12);
            if (y + h > m.h)
                h = m.h - y;

            int ox = (int)(fastRand() % 1001) - 500;
            BitBlt(dw, ox, y, m.w, h, dt, 0, y, SRCCOPY);
        }

        if ((fastRand() % 7) == 0) {
            PatBlt(dw, 0, 0, m.w, m.h, PATINVERT);
        }

        BitBlt(ds, m.x, m.y, m.w, m.h, dw, 0, 0, SRCCOPY);
    }
}

// FX3
void FX3(HDC ds, HDC dt, HDC dw, DWORD e) {
    if (g_m.empty())
        return;

    static const int ix = GetSystemMetrics(SM_CXICON) / 2;
    static const int iy = GetSystemMetrics(SM_CYICON) / 2;
    static HICON warnIcon = LoadIconA(NULL, IDI_WARNING);
    static HICON errIcon = LoadIconA(NULL, IDI_ERROR);
    static DWORD lastMove = 0;

    float progress = (float)e / 30000.0f;
    if (progress > 1.0f)
        progress = 1.0f;

    DWORD now = GetTickCount();
    DWORD moveInterval = (DWORD)(180.0f - progress * 110.0f);
    if (lastMove == 0 || (DWORD)(now - lastMove) >= moveInterval) {
        lastMove = now;
        const MI& cm = g_m[fastRand() % g_m.size()];
        if (cm.w > 0 && cm.h > 0) {
            int cx = cm.x + (int)(fastRand() % (uint32_t)cm.w);
            int cy = cm.y + (int)(fastRand() % (uint32_t)cm.h);
            SetCursorPos(cx, cy);
        }
    }

    POINT cur = {};
    bool hasCur = GetCursorPos(&cur) != FALSE;

    float phase = (float)e * 0.009f;
    float amp = 22.0f + 16.0f * sinf(phase * 0.45f) + progress * 34.0f;
    const int stripH = 4;

    HBRUSH b = getRainbowBrush(ds, (int)(e / FDMS));

    for (size_t i = 0; i < g_m.size(); ++i) {
        const MI& m = g_m[i];
        if (m.w <= 0 || m.h <= 0)
            continue;

        BitBlt(dt, 0, 0, m.w, m.h, ds, m.x, m.y, SRCCOPY);

        for (int y = 0; y < m.h; y += stripH) {
            int h = stripH;
            if (y + h > m.h)
                h = m.h - y;

            float wave = sinf(phase + (float)y * 0.032f)
                       + 0.4f * cosf(phase * 1.35f - (float)y * 0.015f);
            int dx = (int)(wave * amp);
            dx = ((dx % m.w) + m.w) % m.w;

            if (dx == 0) {
                BitBlt(dw, 0, y, m.w, h, dt, 0, y, SRCCOPY);
            } else {
                BitBlt(dw, dx, y, m.w - dx, h, dt, 0, y, SRCCOPY);
                BitBlt(dw, 0, y, dx, h, dt, m.w - dx, y, SRCCOPY);
            }
        }

        const int colW = 32;
        float vAmp = 4.0f + progress * 12.0f;
        for (int x = 0; x < m.w; x += colW) {
            int w = colW;
            if (x + w > m.w)
                w = m.w - x;

            int dy = (int)(sinf(phase * 1.2f + (float)x * 0.025f) * vAmp);
            if (dy != 0) {
                int sy = dy < 0 ? -dy : 0;
                int dstY = dy > 0 ? dy : 0;
                int copyH = m.h - (dy > 0 ? dy : -dy);
                if (copyH > 0) {
                    BitBlt(dt, x, dstY, w, copyH, dw, x, sy, SRCCOPY);
                    BitBlt(dw, x, dstY, w, copyH, dt, x, dstY, SRCCOPY);
                }
            }
        }

        if (b && (fastRand() % (uint32_t)(10 - (int)(progress * 5.0f))) == 0) {
            HBRUSH o = (HBRUSH)SelectObject(dw, b);
            PatBlt(dw, 0, 0, m.w, m.h, PATINVERT);
            SelectObject(dw, o);
        }

        int invCount = 1 + (int)(progress * 4.0f);
        for (int j = 0; j < invCount; ++j) {
            if ((fastRand() % 3) != 0)
                continue;
            int rw = 40 + (int)(fastRand() % (uint32_t)(m.w / 3 + 1));
            int rh = 40 + (int)(fastRand() % (uint32_t)(m.h / 3 + 1));
            if (rw > m.w) rw = m.w;
            if (rh > m.h) rh = m.h;
            int rx = (int)(fastRand() % (uint32_t)(m.w - rw + 1));
            int ry = (int)(fastRand() % (uint32_t)(m.h - rh + 1));
            PatBlt(dw, rx, ry, rw, rh, DSTINVERT);
        }

        if (hasCur && cur.x >= m.x && cur.x < m.x + m.w && cur.y >= m.y && cur.y < m.y + m.h) {
            HICON ic = (fastRand() % 2 == 0) ? warnIcon : errIcon;
            if (ic) {
                DrawIcon(dw, cur.x - m.x - ix, cur.y - m.y - iy, ic);
            }
        }

        BitBlt(ds, m.x, m.y, m.w, m.h, dw, 0, 0, SRCCOPY);
    }
}

// FX4
void FX4(HDC ds, HDC dt, HDC dw, DWORD e) {
    if (g_m.empty())
        return;

    float progress = (float)e / 30000.0f;
    if (progress > 1.0f)
        progress = 1.0f;

    static DWORD lastMove = 0;
    DWORD now = GetTickCount();
    DWORD moveInterval = (DWORD)(180.0f - progress * 110.0f);
    if (lastMove == 0 || (DWORD)(now - lastMove) >= moveInterval) {
        lastMove = now;
        const MI& cm = g_m[fastRand() % g_m.size()];
        if (cm.w > 0 && cm.h > 0) {
            int cx = cm.x + (int)(fastRand() % (uint32_t)cm.w);
            int cy = cm.y + (int)(fastRand() % (uint32_t)cm.h);
            SetCursorPos(cx, cy);
        }
    }

    int srcShake = 8 + (int)(progress * 36.0f);
    int dstShake = 10 + (int)(progress * 32.0f);
    int invMod = 7 - (int)(progress * 4.0f);
    if (invMod < 2)
        invMod = 2;

    HBRUSH b = getRainbowBrush(ds, (int)(e / FDMS));

    for (size_t i = 0; i < g_m.size(); ++i) {
        const MI& m = g_m[i];
        if (m.w < 4 || m.h < 4)
            continue;

        BitBlt(dt, 0, 0, m.w, m.h, ds, m.x, m.y, SRCCOPY);

        int hw = m.w / 2;
        int hh = m.h / 2;
        int rw = m.w - hw;
        int rh = m.h - hh;

        int maxOx = m.w - hw;
        int maxOy = m.h - hh;
        int srcX = (maxOx / 2) + (int)(fastRand() % (uint32_t)(srcShake * 2 + 1)) - srcShake;
        int srcY = (maxOy / 2) + (int)(fastRand() % (uint32_t)(srcShake * 2 + 1)) - srcShake;
        if (srcX < 0) srcX = 0;
        if (srcY < 0) srcY = 0;
        if (srcX > maxOx) srcX = maxOx;
        if (srcY > maxOy) srcY = maxOy;

        SetStretchBltMode(dw, COLORONCOLOR);
        BitBlt(dw, 0, 0, hw, hh, dt, srcX, srcY, SRCCOPY);
        StretchBlt(dw, hw, 0, rw, hh, dt, srcX + hw - 1, srcY, -hw, hh, SRCCOPY);
        StretchBlt(dw, 0, hh, hw, rh, dt, srcX, srcY + hh - 1, hw, -hh, SRCCOPY);
        StretchBlt(dw, hw, hh, rw, rh, dt, srcX + hw - 1, srcY + hh - 1, -hw, -hh, SRCCOPY);

        if ((fastRand() % (uint32_t)invMod) == 0) {
            PatBlt(dw, 0, 0, m.w, m.h, DSTINVERT);
        }

        if (b && (fastRand() % 8) == 0) {
            HBRUSH o = (HBRUSH)SelectObject(dw, b);
            PatBlt(dw, 0, 0, m.w, m.h, PATINVERT);
            SelectObject(dw, o);
        }

        int dx = (int)(fastRand() % (uint32_t)(dstShake * 2 + 1)) - dstShake;
        int dy = (int)(fastRand() % (uint32_t)(dstShake * 2 + 1)) - dstShake;
        BitBlt(dt, 0, 0, m.w, m.h, dw, 0, 0, SRCCOPY);
        BitBlt(dw, dx, dy, m.w, m.h, dt, 0, 0, SRCCOPY);

        BitBlt(ds, m.x, m.y, m.w, m.h, dw, 0, 0, SRCCOPY);
    }
}

// =============================================
// Monitor
// =============================================

// Callback que pega as dimensões de cada monitor conectado
BOOL CALLBACK eM(
    HMONITOR,
    HDC,
    LPRECT r,
    LPARAM
) {
    MI m = {};

    m.x = r->left;
    m.y = r->top;
    m.w = r->right - r->left;
    m.h = r->bottom - r->top;

    g_m.push_back(m);

    return TRUE;
}

// =============================================
// MessageBox
// =============================================

// Gerador aleatório próprio pras messagebox
static inline uint32_t nextRand(uint32_t& s) {
    s ^= s << 13;
    s ^= s >> 17;
    s ^= s << 5;
    return s;
}

// Calcula uma posição aleatória em grade pro messagebox aparecer
static void rMB(int w, int h, int& x, int& y) {
    if (g_m.empty()) {
        x = CW_USEDEFAULT;
        y = CW_USEDEFAULT;
        return;
    }

    static LONG c = 0;
    LONG n = InterlockedIncrement(&c);

    uint32_t rng = (uint32_t)GetTickCount() ^ ((uint32_t)n * 2654435761u);
    if (rng == 0)
        rng = 0x9E3779B9u;

    const MI& m = g_m[nextRand(rng) % g_m.size()];

    int mx = m.w - w;
    int my = m.h - h;
    if (mx < 0) mx = 0;
    if (my < 0) my = 0;

    const int nc = 5;
    const int nr = 4;

    int cx = (int)(n % nc);
    int cy = (int)((n / nc) % nr);

    int cw = mx / nc;
    int ch = my / nr;

    x = m.x + cx * cw + (cw > w ? (int)(nextRand(rng) % (uint32_t)(cw - w + 1)) : 0);
    y = m.y + cy * ch + (ch > h ? (int)(nextRand(rng) % (uint32_t)(ch - h + 1)) : 0);
}

// Hook que intercepta a ativação da janela e joga ela pra posição sorteada
static LRESULT CALLBACK mH(int c, WPARAM wp, LPARAM lp) {
    if (c == HCBT_ACTIVATE) {
        HWND h = (HWND)wp;
        RECT r = {};

        if (GetWindowRect(h, &r)) {
            int w = r.right - r.left;
            int ht = r.bottom - r.top;
            int x = 0;
            int y = 0;

            rMB(w, ht, x, y);

            SetWindowPos(
                h,
                HWND_TOP,
                x,
                y,
                0,
                0,
                SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW
            );
        }
    }

    return CallNextHookEx(NULL, c, wp, lp);
}

// Gera mojibake pro título e corpo do MessageBox
static void gMK(wchar_t* out, size_t maxLen, uint32_t& rng, int mTKS, int mxTKS, bool allowSpaces) {
    static const wchar_t* const tokens[] = {
        L"\x00C3\x00A9", L"\x00C3\x00A3", L"\x00C3\x00A7", L"\x00C3\x00A1",
        L"\x00C3\x00B3", L"\x00C3\x00BA", L"\x00C3\x00AA", L"\x00C3\x00B4",
        L"\x00C3\x00B5", L"\x00C3\x00AD", L"\x00C3\x00A2", L"\x00C3\x00BF",
        L"\x00C3\x0178", L"\x00C3\x2020", L"\x00C3\x00BE", L"\x00C3\x0098",
        L"\x00E2\x20AC\x0153", L"\x00E2\x20AC\x201D", L"\x00E2\x20AC\x2122",
        L"\x00E2\x20AC\x2022", L"\x00E2\x201E\x00A2", L"\x00E2\x201A\x00AC",
        L"\x00C2\x00A9", L"\x00C2\x00AE", L"\x00C2\x00B0", L"\x00C2\x00B1",
        L"\x00C2\x00B5", L"\x00C2\x00B6", L"\x00C2\x00BF", L"\x00C2\x00A1",
        L"\x00C2\x00AB", L"\x00C2\x00BB", L"\x00EF\x00BF\x00BD", L"\x00F0\x0178",
        L"\x00C3", L"\x00C2", L"\x00E2", L"\x20AC", L"\x2122", L"\x0153",
        L"\x017E", L"\x0178", L"\x00A4", L"\x00A7", L"\x2020", L"\x2021",
        L"\x2030", L"\x0160", L"\x0152", L"\x017D", L"\x0192", L"\x00D0",
        L"\x00D1", L"\x00DE", L"\x00DF", L"\x00E6", L"\x00F8", L"\x00FE"
    };
    const size_t tokenCount = sizeof(tokens) / sizeof(tokens[0]);

    int count = mTKS + (int)(nextRand(rng) % (uint32_t)(mxTKS - mTKS + 1));
    size_t pos = 0;

    for (int i = 0; i < count && pos + 1 < maxLen; ++i) {
        if (allowSpaces && i > 0 && (nextRand(rng) % 5) == 0 && pos + 1 < maxLen) {
            out[pos++] = ((nextRand(rng) % 4) == 0) ? L'\n' : L' ';
        }
        const wchar_t* tok = tokens[nextRand(rng) % tokenCount];
        for (size_t j = 0; tok[j] != L'\0' && pos + 1 < maxLen; ++j) {
            out[pos++] = tok[j];
        }
    }

    out[pos] = L'\0';
}

// Monta e abre um messagebox com o hook pra mover ele
static int sMB() {
    static LONG seq = 0;
    LONG id = InterlockedIncrement(&seq);
    uint32_t rng = ((uint32_t)id * 2654435761u) ^ (uint32_t)GetTickCount();
    if (rng == 0)
        rng = 0x9E3779B9u;

    wchar_t title[48];
    wchar_t body[128];
    gMK(title, sizeof(title) / sizeof(title[0]), rng, 5, 10, false);
    gMK(body, sizeof(body) / sizeof(body[0]), rng, 12, 24, true);

    HHOOK h = SetWindowsHookExW(WH_CBT, mH, NULL, GetCurrentThreadId());

    int r = MessageBoxW(
        NULL,
        body,
        title,
        MB_OK | MB_ICONERROR | MB_SYSTEMMODAL
    );

    if (h)
        UnhookWindowsHookEx(h);

    return r;
}

// Thread individual de cada messagebox
static DWORD WINAPI sMT(LPVOID) {
    if (g_r.load(std::memory_order_relaxed))
        sMB();

    return 0;
}

// Thread principal que fica soltando levas de messagebox a cada 10s
DWORD WINAPI mBT(LPVOID) {
    while (g_r.load(std::memory_order_relaxed)) {
        if (g_m.empty())
            break;

        for (int i = 0; i < 20 && g_r.load(std::memory_order_relaxed); ++i) {
            HANDLE h = CreateThread(NULL, 0, sMT, NULL, 0, NULL);
            if (h)
                CloseHandle(h);

            Sleep(10);
        }

        Sleep(10000);
    }

    return 0;
}

// =============================================
// Confirmação
// =============================================

// Mostra os dois avisos antes de rodar os baguio
bool cf() {
    int r =
        MessageBoxW(
            NULL,
            L"This program will show some effects "
            L"on your desktop, play some sounds and crash.\n\n"
            L"Do you want to continue?",
            L"Warning",
            MB_YESNO |
            MB_ICONWARNING |
            MB_SYSTEMMODAL
        );

    if (r != IDYES)
        return false;

    r =
        MessageBoxW(
            NULL,
            L"LAST WARNING!\n\n"
            L"The creator of the program (Gabriel7218) is not "
            L"responsible for any damages to your machine.\n\n"
            L"You really want to start?",
            L"LAST WARNING",
            MB_YESNO |
            MB_ICONWARNING |
            MB_SYSTEMMODAL
        );

    return r == IDYES;
}

// =============================================
// Crash (BSOD)
// =============================================

// Puxa o privilégio de shutdown e força a BSOD via NtRaiseHardError
void kWI() {
    HMODULE ntdll = GetModuleHandleA("ntdll.dll");
    if (!ntdll) return;

    auto RtlAdjustPrivilege = (LONG(WINAPI*)(ULONG, BOOLEAN, BOOLEAN, PBOOLEAN))(void*)GetProcAddress(ntdll, "RtlAdjustPrivilege");
    auto NtRaiseHardError  = (LONG(WINAPI*)(LONG, ULONG, ULONG, PULONG_PTR, ULONG, PULONG))(void*)GetProcAddress(ntdll, "NtRaiseHardError");

    if (RtlAdjustPrivilege && NtRaiseHardError) {
        BOOLEAN out1; ULONG out2;
        RtlAdjustPrivilege(19, TRUE, FALSE, &out1);
        NtRaiseHardError(0xDEADDEAD, 0, 0, nullptr, 6, &out2);
    }
}
