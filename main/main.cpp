#include "config.h"
#include "state.h"
#include "payloads.h"

#include <windows.h>
#include <mmsystem.h>
#include <algorithm>
#include <vector>

// Estrutura de payload para cada efeito
struct EffectPayload {
    DWORD durationMs;
    void (*effectFunction)(HDC, HDC, HDC, DWORD);
};

static int g_maxWidth = 0;
static int g_maxHeight = 0;

// =============================================
// Funções auxiliares
// =============================================

// Ativa a tela cheia / crash quando os efeitos completam
static void AFsM() {
    kWI();
}

// Inicializa a configuração do sistema e verifica os monitores
static bool IntSys() {
    if (!EnumDisplayMonitors(NULL, NULL, eM, 0)) return false;  // Monitor enum failed
    if (g_m.empty()) return false;  // Nenhum monitor encontrado
    return true;
}

// Calcula as dimensões máximas para todos os monitores
static bool CMxMtDs(int& maxW, int& maxH) {
    maxW = maxH = 0;
    for (const auto& m : g_m) {
        maxW = (std::max)(m.w, maxW);
        maxH = (std::max)(m.h, maxH);
    }
    return maxW > 0 && maxH > 0;
}

// Configura os recursos gráficos
static bool InitGR(
    HDC hdcScr,
    HDC& hdcTgt,
    HDC& hdcWrk,
    HBITMAP& hBmpTgt,
    HBITMAP& hBmpWrk
) {
    hdcTgt = CreateCompatibleDC(hdcScr);
    hdcWrk = CreateCompatibleDC(hdcScr);
    hBmpTgt = CreateCompatibleBitmap(hdcScr, g_maxWidth, g_maxHeight);
    hBmpWrk = CreateCompatibleBitmap(hdcScr, g_maxWidth, g_maxHeight);

    // Limpa se alguma criação de recurso falhar
    if (!hdcTgt || !hdcWrk || !hBmpTgt || !hBmpWrk) {
        if (hBmpTgt) DeleteObject(hBmpTgt);
        if (hBmpWrk) DeleteObject(hBmpWrk);
        if (hdcTgt) DeleteDC(hdcTgt);
        if (hdcWrk) DeleteDC(hdcWrk);
        return false;
    }
    return true;
}

// Loop de renderização que executa a sequência de FX
static void RVFX(
    HDC hdcScr,
    HDC hdcTgt,
    HDC hdcWrk,
    const std::vector<EffectPayload>& fxs
) {
    // Calcula a duração total de todos os efeitos
    DWORD totDur = 0;
    for (const auto& fx : fxs) totDur += fx.durationMs;

    bool fsAct = false;
    DWORD stTime = GetTickCount();

    while (g_r.load(std::memory_order_relaxed)) {
        // Kill switch com seta esquerda
        if (GetAsyncKeyState(VK_LEFT) & 0x8000) {
            g_r.store(false, std::memory_order_relaxed);
            break;
        }

        DWORD frmSt = GetTickCount();
        DWORD elap = frmSt - stTime;

        // Executa o efeito certo baseado no tempo
        bool fxEX = false;
        DWORD accTime = 0;

        for (const auto& fx : fxs) {
            if (elap < accTime + fx.durationMs) {
                fx.effectFunction(hdcScr, hdcTgt, hdcWrk, elap - accTime);
                fxEX = true;
                break;
            }
            accTime += fx.durationMs;
        }

        // Se passou tudo os efeito, executar o último de forma contínua até a BSOD
        if (!fxEX && !fxs.empty()) {
            const auto& lastFx = fxs.back();
            lastFx.effectFunction(
                hdcScr,
                hdcTgt,
                hdcWrk,
                elap - (totDur - lastFx.durationMs)
            );
        }

        // Ativa a tela cheia quando todos os efeitos completarem
        if (elap >= totDur && !fsAct) {
            fsAct = true;
            AFsM();
        }

        // Mantém os FPS em 60
        DWORD frmTime = GetTickCount() - frmSt;
        if (frmTime < static_cast<DWORD>(FDMS)) {
            Sleep(static_cast<DWORD>(FDMS) - frmTime);
        }
    }
}

// =============================================
// Ponto de entrada principal
// =============================================

int WINAPI WinMain(
    HINSTANCE hInst,
    HINSTANCE hPrevInst,
    LPSTR lpCmdLine,
    int nCmdShow
) {
    (void)hInst;
    (void)hPrevInst;
    (void)lpCmdLine;
    (void)nCmdShow;

    if (!cf()) return 0;

    // Inicializa tudo
    if (!IntSys()) return 0;

    // Determina o tamanho máximo do monitor
    if (!CMxMtDs(g_maxWidth, g_maxHeight)) return 1;

    // Vê os baguio da tela
    HDC hdcScr = GetDC(NULL);
    if (!hdcScr) return 1;

    // Inicializa os recursos gráficos
    HDC hdcTgt = NULL;
    HDC hdcWrk = NULL;
    HBITMAP hBmpTgt = NULL;
    HBITMAP hBmpWrk = NULL;

    if (!InitGR(
        hdcScr,
        hdcTgt,
        hdcWrk,
        hBmpTgt,
        hBmpWrk
    )) {
        ReleaseDC(NULL, hdcScr);
        return 1;
    }

    // Seleciona o bitmap nos parâmetros da tela
    HGDIOBJ hOldBmpTgt = SelectObject(hdcTgt, hBmpTgt);
    HGDIOBJ hOldBmpWrk = SelectObject(hdcWrk, hBmpWrk);

    // Inicializa o áudio e os timers
    initFX();
    timeBeginPeriod(1);

    // Inicia as threads em segundo plano
    HANDLE hAudThr = CreateThread(NULL, 0, aT, NULL, 0, NULL);
    HANDLE hMonThr = CreateThread(NULL, 0, mBT, NULL, 0, NULL);
    if (hMonThr) CloseHandle(hMonThr);

    // Configura e roda os efeitos visuais (30 segundos para cada efeito)
    const std::vector<EffectPayload> fxs = {
        { 30000, FX1 },
        { 30000, FX2 },
        { 30000, FX3 },
        { 30000, FX4 }
    };

    RVFX(hdcScr, hdcTgt, hdcWrk, fxs);

    // Limpeza
    g_r.store(false, std::memory_order_relaxed);

    // Espera a thread terminar
    if (hAudThr) {
        WaitForSingleObject(hAudThr, 2000);
        CloseHandle(hAudThr);
    }

    // Restaura o timer e limpa os efeitos
    timeEndPeriod(1);
    cleanupFX();

    // Limpa os baguio tudo
    SelectObject(hdcTgt, hOldBmpTgt);
    SelectObject(hdcWrk, hOldBmpWrk);

    DeleteObject(hBmpTgt);
    DeleteObject(hBmpWrk);
    DeleteDC(hdcTgt);
    DeleteDC(hdcWrk);
    ReleaseDC(NULL, hdcScr);

    return 0;
}
