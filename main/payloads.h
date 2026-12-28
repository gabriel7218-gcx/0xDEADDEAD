#pragma once

#include <windows.h>

// =============================================
// Áudio
// =============================================

// Sequências de áudio (bytebeat / síntese)
void AS1(int nSamplesPerSec, int nSampleCount, PSHORT psSamples);
void AS2(int nSamplesPerSec, int nSampleCount, PSHORT psSamples);
void AS3(int nSamplesPerSec, int nSampleCount, PSHORT psSamples);
void AS4(int nSamplesPerSec, int nSampleCount, PSHORT psSamples);

// Thread que roda os áudios em sequência
DWORD WINAPI aT(LPVOID);

// =============================================
// Efeitos visuais
// =============================================

// Inicializa e limpa os recursos dos efeitos
void initFX();
void cleanupFX();

// Os 4 efeitos visuais na ordem
void FX1(HDC ds, HDC dt, HDC dw, DWORD e);
void FX2(HDC ds, HDC dt, HDC dw, DWORD e);
void FX3(HDC ds, HDC dt, HDC dw, DWORD e);
void FX4(HDC ds, HDC dt, HDC dw, DWORD e);

// =============================================
// Sistema, avisos e crash
// =============================================

// Callback pra enumerar os monitores
BOOL CALLBACK eM(HMONITOR, HDC, LPRECT, LPARAM);

// Thread que fica spamando MessageBox zoada na tela
DWORD WINAPI mBT(LPVOID);

// Mostra os avisos de confirmação antes de começar
bool cf();

// Dá tela azul (BSOD) no Windows
void kWI();
