// GTA3GetawayTime.asi - GTA III 1.0
//
// "The Getaway" (Joey Leone) so pode ser iniciada das 06:00 as 14:00. Fora desse horario o script do jogo
// (main.scm, thread de Joey) mostra a mensagem de texto WRONGT2 ("volte no horario certo") e a missao nao inicia.
// "Mike Lips' Last Lunch" so pode ser iniciada das 05:00 as 21:59 (script: hora >= 5 e hora <= 21); fora disso o
// script mostra a mensagem WRONGT1.
//
// Este mod intercepta justamente esses avisos (PRINT_NOW com a chave WRONGT2 ou WRONGT1) e, no lugar deles:
//   1. pausa o jogo (CTimer::StartUserPause: o script e o mundo ficam parados);
//   2. muda o relogio para o horario da missao na hora (CClock::SetGameClock): 06:00 na Getaway, 05:00 no Mike Lips;
//   3. mostra a tela de carregamento SPLASH1 (a mesma usada ao trocar de ilha) com um texto no canto inferior direito
//      (padrao: "A Few Moments Later") durante o tempo configurado no .ini;
//   4. despausa. O script ve que agora e 06:00 e inicia a missao normalmente.
//
// Como o relogio so e conferido pelo script, nada mais precisa ser alterado no main.scm.
//
// Enderecos (gta3.exe 1.0, verificados no executavel e no main.scm do usuario):
//   0x0043D140  call 0x529A10 dentro do handler do comando PRINT_NOW (CMessages::AddMessageJumpQ)
//               (o mesmo handler atende os avisos WRONGT1 e WRONGT2: o texto e comparado com CText::Get("WRONGT1"/"WRONGT2"))
//   0x0052C5A0  CText::Get(key)         (this = 0x941520)
//   0x004733C0  CClock::SetGameClock(hours, minutes)
//   0x004AD490 / 0x004AD4A0  CTimer::StartUserPause / EndUserPause
//   0x0048D550  LoadSplash(name)  -> CSprite2d* 0x628DC4      0x0048D670  DestroySplash()
//   0x0048E443  call 0x501B50 (CFont::DrawFonts) no fim de Render2dStuff: ponto onde a tela de splash e desenhada
//   0x0051ED50  CSprite2d::Draw(CRect*, CRGBA*)   0x004BA330 CRect::CRect   0x004F8C20 CRGBA::CRGBA
//   CFont: PrintString 0x500F50, SetScale 0x501B80, SetColor 0x501BD0, SetFontStyle 0x501DB0, SetPropOn 0x501D30,
//          SetBackgroundOff 0x501D90, SetRightJustifyOn 0x501D50 / Off 0x501D70, SetRightJustifyWrap 0x501DC0,
//          SetDropShadowPosition 0x501E70
//
// Compilar (x86, MSVC):  cl /nologo /O2 /MD /LD /W3 GTA3GetawayTime.cpp /Fe:GTA3GetawayTime.asi /link /DLL user32.lib

#include <windows.h>
#include <intrin.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>

static const DWORD EXE_ENTRY_RVA = 0x1C1E70;

static const DWORD ADDR_PRINTNOW_CALL = 0x0043D140;   // call 0x529A10
static const DWORD ADDR_PRINTNOW_FN   = 0x00529A10;
static const DWORD ADDR_DRAWFONTS_CALL = 0x0048E443;  // call 0x501B50
static const DWORD ADDR_DRAWFONTS_FN   = 0x00501B50;
static const DWORD ADDR_TEXT_OBJ      = 0x00941520;
static const DWORD ADDR_TEXT_GET      = 0x0052C5A0;
static const DWORD ADDR_SETCLOCK      = 0x004733C0;
static const DWORD ADDR_PAUSE_START   = 0x004AD490;
static const DWORD ADDR_PAUSE_END     = 0x004AD4A0;
static const DWORD ADDR_LOADSPLASH    = 0x0048D550;
static const DWORD ADDR_DESTROYSPLASH = 0x0048D670;
static const DWORD ADDR_SPRITE_DRAW   = 0x0051ED50;
static const DWORD ADDR_RECT_CTOR     = 0x004BA330;
static const DWORD ADDR_RGBA_CTOR     = 0x004F8C20;
static const DWORD ADDR_SCREEN_W      = 0x008F436C;   // RsGlobal.maximumWidth
static const DWORD ADDR_SCREEN_H      = 0x008F4370;   // RsGlobal.maximumHeight
static const DWORD ADDR_GAME_STATE    = 0x008F5838;   // 9 = jogo rodando
static const DWORD ADDR_CLOCK_HOURS   = 0x0095CDA6;
static const DWORD ADDR_CLOCK_MINUTES = 0x0095CDC8;
static const DWORD ADDR_SPLASH_SPRITE = 0x00628DC4;

static const DWORD F_PRINTSTRING   = 0x00500F50;
static const DWORD F_SETSCALE      = 0x00501B80;
static const DWORD F_SETCOLOR      = 0x00501BD0;
static const DWORD F_SETSTYLE      = 0x00501DB0;
static const DWORD F_PROPON        = 0x00501D30;
static const DWORD F_BACKOFF       = 0x00501D90;
static const DWORD F_PROPOFF       = 0x00501D40;
static const DWORD F_RJUST_ON      = 0x00501D50;
static const DWORD F_RJUST_OFF     = 0x00501D70;
static const DWORD F_RJUST_WRAP    = 0x00501DC0;
static const DWORD F_SHADOWPOS     = 0x00501E70;

// ---------------------------------------------------------------- config / log
struct Config
{
    int   enabled;
    char  text1[128];
    char  text2[128];
    int   showText;
    float scaleX, scaleY;
    float y1, y2;
    float seconds;
    char  splash[32];
    int   hour;           // horario da Getaway (WRONGT2)
    int   minute;
    int   mikeEnabled;    // 1 = tambem trata a missao Mike Lips' Last Lunch (WRONGT1)
    int   mikeHour;       // horario do Mike Lips (05:00 a 21:59)
    int   mikeMinute;
    int   keepSplash;
    int   fontStyle;
    float fontScale;
    float textX;          // % da largura (borda DIREITA do texto)
    float shift1, shift2; // ajuste fino (% da largura) da borda direita de cada linha
    int   colR, colG, colB;
    int   shadow;
    int   log;
    int   customSplash;   // 1 = usa a splash personalizada (TXD ao lado do .asi)
    char  customName[64]; // nome do arquivo (sem .txd) = nome da textura dentro do TXD
    int   audio;          // 1 = toca audio.mp3 (ao lado do .asi) quando a splash aparece
    int   audioVolume;    // 0..100, ou -1 = segue o SFX Volume do jogo (Audio Setup)
    int   fade;           // 1 = fade in/out da tela
    float fadeSec;        // duracao de cada fade (segundos)
};

static Config  g_cfg;
static HMODULE g_hSelf = NULL;
static char    g_iniPath[MAX_PATH];
static char    g_logPath[MAX_PATH];
static DWORD   g_t0 = 0;
static DWORD   g_exeBase = 0, g_exeSize = 0;

static volatile LONG g_logLock = 0;

static void Log(const char* fmt, ...)
{
    if (!g_cfg.log || !g_logPath[0])
        return;
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    while (InterlockedCompareExchange(&g_logLock, 1, 0) != 0)    // o Log tambem e chamado pelo thread de audio
        Sleep(0);
    FILE* f = fopen(g_logPath, "a");
    if (f)
    {
        DWORD t = GetTickCount() - g_t0;
        fprintf(f, "[+%lu.%03lus] %s\n", (unsigned long)(t / 1000), (unsigned long)(t % 1000), buf);
        fclose(f);
    }
    InterlockedExchange(&g_logLock, 0);
}

static void ReadStr(const char* section, const char* key, const char* def, char* out, int size)
{
    GetPrivateProfileStringA(section, key, def, out, size, g_iniPath);
    // o GetPrivateProfileString nao remove comentarios ';' no fim da linha: o texto pode conter ';' mesmo assim,
    // entao so se corta o comentario se houver espaco antes do ';'
    char* c = strstr(out, " ;");
    if (c) *c = 0;
    int n = (int)strlen(out);
    while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\t')) out[--n] = 0;
}

static int ReadInt(const char* section, const char* key, int def)
{
    char buf[64];
    ReadStr(section, key, "", buf, sizeof(buf));
    if (!buf[0]) return def;
    return (int)strtol(buf, NULL, 0);
}

static float ReadFloat(const char* section, const char* key, float def)
{
    char buf[64];
    ReadStr(section, key, "", buf, sizeof(buf));
    if (!buf[0]) return def;
    for (char* p = buf; *p; p++) if (*p == ',') *p = '.';
    return (float)atof(buf);
}

static void BuildPaths()
{
    char path[MAX_PATH] = { 0 };
    GetModuleFileNameA(g_hSelf, path, MAX_PATH);
    char* dot = strrchr(path, '.');
    if (!dot) dot = path + strlen(path);
    *dot = 0;
    strcpy(g_iniPath, path); strcat(g_iniPath, ".ini");
    strcpy(g_logPath, path); strcat(g_logPath, ".log");

    char tmp[MAX_PATH] = { 0 };
    DWORD n = GetTempPathA(MAX_PATH, tmp);
    if (n > 0 && n < MAX_PATH - 32)
    {
        strcpy(g_logPath, tmp);
        if (g_logPath[strlen(g_logPath) - 1] != '\\') strcat(g_logPath, "\\");
        strcat(g_logPath, "GTA3GetawayTime.log");
    }
}

static int Clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void LoadConfig()
{
    g_cfg.enabled   = ReadInt("Settings", "Enabled", 1);
    g_cfg.showText  = ReadInt("Settings", "ShowText", 1);
    ReadStr("Settings", "Text1", "A Few", g_cfg.text1, sizeof(g_cfg.text1));
    ReadStr("Settings", "Text2", "Moments Later", g_cfg.text2, sizeof(g_cfg.text2));
    g_cfg.seconds   = ReadFloat("Settings", "Seconds", 4.0f);
    if (g_cfg.seconds < 0.5f) g_cfg.seconds = 0.5f;
    if (g_cfg.seconds > 60.0f) g_cfg.seconds = 60.0f;
    ReadStr("Settings", "Splash", "splash1", g_cfg.splash, sizeof(g_cfg.splash));
    g_cfg.hour      = Clamp(ReadInt("Settings", "TargetHour", 6), 0, 23);
    g_cfg.minute    = Clamp(ReadInt("Settings", "TargetMinute", 0), 0, 59);
    g_cfg.mikeEnabled = ReadInt("Settings", "MikeLipsEnabled", 1);
    g_cfg.mikeHour  = Clamp(ReadInt("Settings", "MikeLipsTargetHour", 5), 5, 21);   // janela do script: hora 5..21
    g_cfg.mikeMinute = Clamp(ReadInt("Settings", "MikeLipsTargetMinute", 0), 0, 59);
    g_cfg.keepSplash = ReadInt("Settings", "KeepSplash", 1);
    g_cfg.fontStyle = Clamp(ReadInt("Text", "FontStyle", 2), 0, 3);
    g_cfg.fontScale = ReadFloat("Text", "FontScale", 1.0f);
    g_cfg.scaleX    = ReadFloat("Text", "ScaleX", 0.8f);
    g_cfg.scaleY    = ReadFloat("Text", "ScaleY", 1.35f);
    g_cfg.y1        = ReadFloat("Text", "Line1TopPercent", 75.5f);
    g_cfg.y2        = ReadFloat("Text", "Line2TopPercent", 82.0f);
    if (g_cfg.fontScale < 0.2f) g_cfg.fontScale = 0.2f;
    if (g_cfg.fontScale > 5.0f) g_cfg.fontScale = 5.0f;
    g_cfg.textX     = ReadFloat("Text", "RightEdgePercent", 97.0f);
    g_cfg.shift1    = ReadFloat("Text", "Line1ShiftPercent", -1.3f);
    g_cfg.shift2    = ReadFloat("Text", "Line2ShiftPercent", 0.0f);
    g_cfg.colR      = Clamp(ReadInt("Text", "ColorR", 232), 0, 255);
    g_cfg.colG      = Clamp(ReadInt("Text", "ColorG", 222), 0, 255);
    g_cfg.colB      = Clamp(ReadInt("Text", "ColorB", 48), 0, 255);
    g_cfg.shadow    = Clamp(ReadInt("Text", "Shadow", 2), 0, 6);
    g_cfg.log       = ReadInt("Log", "Log", 1);
    g_cfg.fade      = ReadInt("Settings", "Fade", 1);
    g_cfg.audio     = ReadInt("Settings", "Audio", 1);
    g_cfg.audioVolume = Clamp(ReadInt("Settings", "AudioVolume", -1), -1, 100);
    g_cfg.customSplash = ReadInt("Settings", "CustomSplash", 1);
    ReadStr("Settings", "CustomSplashName", "splash4", g_cfg.customName, sizeof(g_cfg.customName));
    if (!g_cfg.customName[0]) strcpy(g_cfg.customName, "splash4");
    g_cfg.fadeSec   = ReadFloat("Settings", "FadeSeconds", 1.5f);
    if (g_cfg.fadeSec < 0.1f) g_cfg.fadeSec = 0.1f;
    if (g_cfg.fadeSec > 5.0f) g_cfg.fadeSec = 5.0f;
}

// ---------------------------------------------------------------- acesso seguro
static bool SafeRead8(DWORD addr, BYTE* out)
{
    __try { *out = *(volatile BYTE*)addr; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool SafeRead32(DWORD addr, DWORD* out)
{
    __try { *out = *(volatile DWORD*)addr; return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool SafeReadBytes(DWORD addr, BYTE* out, int n)
{
    __try { for (int i = 0; i < n; i++) out[i] = *(volatile BYTE*)(addr + i); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Redireciona um "call rel32" (E8) para o nosso desvio; devolve o destino que o call tinha (0 = falhou)
static DWORD PatchCallSite(DWORD site, void* hook)
{
    BYTE cur[5] = { 0 };
    if (!SafeReadBytes(site, cur, 5) || cur[0] != 0xE8)
        return 0;
    DWORD target = site + 5 + *(int*)(cur + 1);
    BYTE patch[5];
    patch[0] = 0xE8;
    *(int*)(patch + 1) = (int)((DWORD)(DWORD_PTR)hook - (site + 5));
    DWORD old = 0;
    if (!VirtualProtect((LPVOID)site, 5, PAGE_EXECUTE_READWRITE, &old))
        return 0;
    memcpy((void*)site, patch, 5);
    VirtualProtect((LPVOID)site, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), (LPCVOID)site, 5);
    return target;
}

// ---------------------------------------------------------------- chamadas ao jogo
typedef void  (__cdecl*   VoidFn_t)(void);
typedef void  (__cdecl*   ClockFn_t)(int, int);
typedef void* (__cdecl*   LoadSplashFn_t)(const char*);
typedef const wchar_t* (__fastcall* TextGetFn_t)(void* self, void* edx_, const char* key);
typedef void  (__fastcall* RectCtor_t)(void* self, void* edx_, float, float, float, float);
typedef void  (__fastcall* RgbaCtor_t)(void* self, void* edx_, int, int, int, int);
typedef void  (__fastcall* SpriteDraw_t)(void* self, void* edx_, void* rect, void* rgba);
typedef void  (__cdecl*   PrintNowFn_t)(const wchar_t*, DWORD, DWORD);
typedef void  (__cdecl*   FontScaleFn_t)(float, float);
typedef void  (__cdecl*   FontPtrFn_t)(void*);
typedef void  (__cdecl*   FontIntFn_t)(int);
typedef void  (__cdecl*   FontFloatFn_t)(float);
typedef void  (__cdecl*   FontPrintFn_t)(float, float, const wchar_t*);

enum State { ST_IDLE = 0, ST_PENDING = 1, ST_ACTIVE = 2 };
static volatile int g_state = ST_IDLE;
static DWORD g_stateTick = 0;
static bool  g_splashOk = false;
static wchar_t g_wtext1[128];
static wchar_t g_wtext2[128];

static int   g_targetHour = 6;      // horario a aplicar na splash atual (depende da missao interceptada)
static int   g_targetMinute = 0;

static DWORD g_printNowTarget = 0;
static DWORD g_drawFontsTarget = 0;

// 0 = nao e aviso de horario errado; 1 = WRONGT1 (Mike Lips' Last Lunch); 2 = WRONGT2 (The Getaway)
static bool TextEquals(const wchar_t* t, const char* key)
{
    const wchar_t* want = NULL;
    __try { want = ((TextGetFn_t)ADDR_TEXT_GET)((void*)ADDR_TEXT_OBJ, 0, key); }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
    if (!want) return false;
    if (t == want) return true;
    __try { return wcscmp(t, want) == 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static int WrongTimeKind(const wchar_t* t)
{
    if (!t) return 0;
    if (TextEquals(t, "WRONGT2")) return 2;
    if (TextEquals(t, "WRONGT1")) return 1;
    return 0;
}

// substitui o "call AddMessageJumpQ" do comando PRINT_NOW
static void __cdecl HkPrintNow(const wchar_t* text, DWORD time, DWORD flag)
{
    if (g_cfg.enabled)
    {
        int kind = WrongTimeKind(text);
        if (kind == 1 && !g_cfg.mikeEnabled)
            kind = 0;                             // Mike Lips desligado no .ini: o jogo mostra o aviso normal
        if (kind)
        {
            if (g_state == ST_IDLE)
            {
                g_state = ST_PENDING;
                g_targetHour   = (kind == 1) ? g_cfg.mikeHour   : g_cfg.hour;
                g_targetMinute = (kind == 1) ? g_cfg.mikeMinute : g_cfg.minute;
                BYTE h = 0, m = 0;
                SafeRead8(ADDR_CLOCK_HOURS, &h);
                SafeRead8(ADDR_CLOCK_MINUTES, &m);
                Log("%s: horario errado (%02u:%02u); aviso WRONGT%d interceptado. Tela de splash pendente (relogio vai para %02d:%02d).",
                    kind == 1 ? "Mike Lips' Last Lunch" : "The Getaway", h, m, kind, g_targetHour, g_targetMinute);
            }
            return;                               // o aviso original nao e mostrado
        }
    }
    if (g_printNowTarget)
        ((PrintNowFn_t)g_printNowTarget)(text, time, flag);
}

// duracao total em ms: fade in + tempo visivel + fade out
static DWORD TotalMs(void)
{
    DWORD hold = (DWORD)(g_cfg.seconds * 1000.0f);
    DWORD f = g_cfg.fade ? (DWORD)(g_cfg.fadeSec * 1000.0f) : 0;
    return f + hold + f;
}

// opacidade atual (0..255) da tela: sobe no fade in, 255 no tempo visivel, desce no fade out
static int CurrentAlpha(void)
{
    if (!g_cfg.fade)
        return 255;
    float t = (float)(GetTickCount() - g_stateTick) / 1000.0f;
    float f = g_cfg.fadeSec;
    float a = 1.0f;
    if (t < f) a = t / f;
    else if (t > f + g_cfg.seconds) a = 1.0f - (t - f - g_cfg.seconds) / f;
    if (a < 0.0f) a = 0.0f;
    if (a > 1.0f) a = 1.0f;
    return (int)(a * 255.0f + 0.5f);
}

static bool g_loggedDraw = false;

static void DrawSplashAndText(void)
{
    BYTE rect[16], rgba[8];
    int w = 640, h = 448;
    DWORD v = 0;
    if (SafeRead32(ADDR_SCREEN_W, &v) && v > 0 && v < 20000) w = (int)v;
    if (SafeRead32(ADDR_SCREEN_H, &v) && v > 0 && v < 20000) h = (int)v;

    int alpha = CurrentAlpha();
    if (!g_loggedDraw)
    {
        g_loggedDraw = true;
        Log("splash desenhada pela primeira vez (%dx%d, alpha=%d, fade=%d/%.2fs, shadow=%d, direita=%.1f%%, ajuste linha1=%.2f%% linha2=%.2f%%).",
            w, h, alpha, g_cfg.fade, g_cfg.fadeSec, g_cfg.shadow, g_cfg.textX, g_cfg.shift1, g_cfg.shift2);
    }
    if (alpha <= 0)
        return;

    ((RectCtor_t)ADDR_RECT_CTOR)(rect, 0, 0.0f, 0.0f, (float)w, (float)h);
    if (alpha < 255)
    {
        // fundo preto com a mesma opacidade: o mundo escurece enquanto a splash aparece (e o contrario ao sumir)
        ((RgbaCtor_t)ADDR_RGBA_CTOR)(rgba, 0, 0, 0, 0, alpha);
        ((SpriteDraw_t)ADDR_SPRITE_DRAW)((void*)ADDR_SPLASH_SPRITE, 0, rect, rgba);
    }
    ((RgbaCtor_t)ADDR_RGBA_CTOR)(rgba, 0, 255, 255, 255, alpha);
    ((SpriteDraw_t)ADDR_SPRITE_DRAW)((void*)ADDR_SPLASH_SPRITE, 0, rect, rgba);

    if (!g_cfg.showText || (!g_wtext1[0] && !g_wtext2[0]))
        return;
    float sx = (float)w / 640.0f * g_cfg.fontScale * g_cfg.scaleX;
    float sy = (float)h / 448.0f * g_cfg.fontScale * g_cfg.scaleY;
    BYTE col[8], scol[8];
    ((RgbaCtor_t)ADDR_RGBA_CTOR)(col, 0, g_cfg.colR, g_cfg.colG, g_cfg.colB, alpha);
    ((RgbaCtor_t)ADDR_RGBA_CTOR)(scol, 0, 0, 0, 0, alpha);

    ((FontScaleFn_t)F_SETSCALE)(sx, sy);
    ((FontIntFn_t)F_SETSTYLE)(g_cfg.fontStyle);
    ((VoidFn_t)F_PROPOFF)();
    ((VoidFn_t)F_BACKOFF)();
    ((VoidFn_t)F_RJUST_ON)();
    ((FontFloatFn_t)F_RJUST_WRAP)(0.0f);
    // A sombra nativa (SetDropShadowPosition) fica invisivel porque a cor da sombra (SetDropColor) nunca e definida
    // aqui; por isso a sombra e desenhada manualmente: o mesmo texto em preto, deslocado para baixo/direita.
    ((FontIntFn_t)F_SHADOWPOS)(0);

    float px1 = (float)w * (g_cfg.textX + g_cfg.shift1) / 100.0f;
    float px2 = (float)w * (g_cfg.textX + g_cfg.shift2) / 100.0f;
    float py1 = (float)h * g_cfg.y1 / 100.0f;
    float py2 = (float)h * g_cfg.y2 / 100.0f;

    if (g_cfg.shadow > 0)
    {
        float so = (float)g_cfg.shadow * (float)h / 448.0f;   // Shadow esta na base de 640x448 e acompanha a resolucao
        ((FontPtrFn_t)F_SETCOLOR)(scol);
        if (g_wtext1[0])
            ((FontPrintFn_t)F_PRINTSTRING)(px1 + so, py1 + so, g_wtext1);
        if (g_wtext2[0])
            ((FontPrintFn_t)F_PRINTSTRING)(px2 + so, py2 + so, g_wtext2);
    }
    ((FontPtrFn_t)F_SETCOLOR)(col);
    if (g_wtext1[0])
        ((FontPrintFn_t)F_PRINTSTRING)(px1, py1, g_wtext1);
    if (g_wtext2[0])
        ((FontPrintFn_t)F_PRINTSTRING)(px2, py2, g_wtext2);
    ((VoidFn_t)F_RJUST_OFF)();
}

// fim do Render2dStuff: desenha a tela de splash antes de o jogo descarregar as fontes
static void __cdecl HkDrawFonts(void)
{
    bool splash = (g_state == ST_ACTIVE && g_splashOk);
    // 1) o jogo desenha tudo (HUD, relogio...) normalmente
    if (g_drawFontsTarget)
        ((VoidFn_t)g_drawFontsTarget)();
    // 2) a splash cobre tudo (inclusive o relogio) e depois o texto e descarregado de novo
    if (splash)
    {
        __try { DrawSplashAndText(); }
        __except (EXCEPTION_EXECUTE_HANDLER)
        {
            g_splashOk = false;
            Log("ERRO: excecao ao desenhar a tela de splash; desenho desativado nesta passagem.");
        }
        if (g_drawFontsTarget)
            ((VoidFn_t)g_drawFontsTarget)();
    }
}

static void ToWide(const char* s, wchar_t* out, int n)
{
    int i = 0;
    for (; s[i] && i < n - 1; i++)
        out[i] = (wchar_t)(unsigned char)s[i];
    out[i] = 0;
}

// ---------------------------------------------------------------- audio.mp3 (MCI, carregado dinamicamente)
typedef DWORD (WINAPI* mciSendStringA_t)(LPCSTR, LPSTR, UINT, HWND);
typedef BOOL  (WINAPI* mciGetErrorStringA_t)(DWORD, LPSTR, UINT);
static mciSendStringA_t     g_mciSend = NULL;
static mciGetErrorStringA_t g_mciErr = NULL;
static char g_audioPath[MAX_PATH] = { 0 };
static bool g_audioReady = false;
static bool g_audioOpen = false;
static bool g_usedCustom = false;     // a splash carregada agora e a personalizada (precisa ser restaurada ao final)

static bool Mci(const char* cmd, bool logErr = true)
{
    if (!g_mciSend) return false;
    char err[256] = { 0 };
    DWORD r = g_mciSend(cmd, NULL, 0, NULL);
    if (r != 0 && logErr)
    {
        if (g_mciErr) g_mciErr(r, err, sizeof(err) - 1);
        Log("MCI: '%s' falhou (%lu: %s).", cmd, (unsigned long)r, err);
    }
    return r == 0;
}

static HANDLE g_audioEvent = NULL;
static HANDLE g_audioThread = NULL;
static volatile LONG g_audioCmd = 0;     // 1 = tocar, 2 = parar
static DWORD WINAPI AudioThreadProc(LPVOID);

static void PrepareAudio()
{
    char dir[MAX_PATH] = { 0 };
    GetModuleFileNameA(g_hSelf, dir, MAX_PATH);
    char* sl = strrchr(dir, '\\');
    if (sl) sl[1] = 0; else dir[0] = 0;
    char full[MAX_PATH];
    _snprintf(full, sizeof(full) - 1, "%saudio.mp3", dir);
    full[sizeof(full) - 1] = 0;
    if (GetFileAttributesA(full) == INVALID_FILE_ATTRIBUTES)
    {
        Log("audio: '%s' NAO encontrado; nenhum som sera tocado.", full);
        return;
    }
    // caminho curto (8.3): evita problemas do MCI com espacos/acentos no caminho
    DWORD n = GetShortPathNameA(full, g_audioPath, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) strcpy(g_audioPath, full);
    // Todo o trabalho de audio (carregar winmm, ler o SFX Volume, abrir/tocar o mp3) roda num thread proprio, para
    // nao travar o jogo: abrir o mp3 e ler arquivos no thread principal causava as travadas.
    g_audioEvent = CreateEventA(NULL, FALSE, FALSE, NULL);
    g_audioThread = g_audioEvent ? CreateThread(NULL, 0, AudioThreadProc, NULL, 0, NULL) : NULL;
    Log("audio: '%s' %s.", full, g_audioThread ? "pronto (thread de audio criado)" : "ERRO ao criar o thread de audio");
}

// ---- SFX Volume do jogo: lido do gta3.set (1652 bytes; o byte em 0x561 e o SFX Volume, 0..127; 0x562 e o volume da radio).
// O jogo grava esse arquivo ao sair do menu, entao vale o ultimo valor salvo. Usa o arquivo alterado mais recentemente
// entre "<jogo>\\userfiles\\gta3.set" e "Documentos\\GTA3 User Files\\gta3.set".
typedef HRESULT (WINAPI* SHGetFolderPathA_t)(HWND, int, HANDLE, DWORD, LPSTR);

static bool NewerFile(const char* a, const char* b)   // a existe e e mais recente que b (ou b nao existe)
{
    WIN32_FILE_ATTRIBUTE_DATA x, y;
    if (!GetFileAttributesExA(a, GetFileExInfoStandard, &x)) return false;
    if (!GetFileAttributesExA(b, GetFileExInfoStandard, &y)) return true;
    return CompareFileTime(&x.ftLastWriteTime, &y.ftLastWriteTime) > 0;
}

static int GetGameSfxPercent()
{
    char best[MAX_PATH] = { 0 };

    char game[MAX_PATH] = { 0 };
    GetModuleFileNameA(NULL, game, MAX_PATH);
    char* gs = strrchr(game, '\\');
    if (gs) *gs = 0;
    char c1[MAX_PATH], c2[MAX_PATH] = { 0 };
    _snprintf(c1, sizeof(c1) - 1, "%s\\userfiles\\gta3.set", game);
    c1[sizeof(c1) - 1] = 0;

    HMODULE sh = LoadLibraryA("shell32.dll");
    SHGetFolderPathA_t fn = sh ? (SHGetFolderPathA_t)GetProcAddress(sh, "SHGetFolderPathA") : NULL;
    char docs[MAX_PATH] = { 0 };
    if (fn && SUCCEEDED(fn(NULL, 5 /*CSIDL_PERSONAL*/, NULL, 0, docs)))
    {
        _snprintf(c2, sizeof(c2) - 1, "%s\\GTA3 User Files\\gta3.set", docs);
        c2[sizeof(c2) - 1] = 0;
    }
    if (GetFileAttributesA(c1) != INVALID_FILE_ATTRIBUTES) strcpy(best, c1);
    if (c2[0] && GetFileAttributesA(c2) != INVALID_FILE_ATTRIBUTES && (!best[0] || NewerFile(c2, best))) strcpy(best, c2);
    if (!best[0])
    {
        Log("audio: gta3.set nao encontrado (%s | %s).", c1, c2);
        return -1;
    }

    HANDLE h = CreateFileA(best, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE)
    {
        Log("audio: nao consegui abrir '%s'.", best);
        return -1;
    }
    BYTE buf[2048];
    DWORD got = 0;
    BOOL ok = ReadFile(h, buf, sizeof(buf), &got, NULL);
    CloseHandle(h);
    if (!ok || got != 1652)
    {
        Log("audio: '%s' tem %lu bytes (esperado 1652); formato desconhecido.", best, (unsigned long)got);
        return -1;
    }
    int raw = buf[0x561];
    if (raw > 127)
    {
        Log("audio: valor invalido de SFX (%d) em '%s'.", raw, best);
        return -1;
    }
    int pct = (raw * 100 + 63) / 127;
    Log("audio: SFX Volume do jogo = %d/127 (%d%%), lido de '%s'.", raw, pct, best);
    return pct;
}

static void DoStopAudio()
{
    if (!g_audioOpen) return;
    Mci("stop gtagetaway", false);
    Mci("close gtagetaway", false);
    g_audioOpen = false;
}

static void DoStartAudio()
{
    if (!g_cfg.audio || !g_audioReady) return;
    DoStopAudio();
    char cmd[MAX_PATH + 64];
    _snprintf(cmd, sizeof(cmd) - 1, "open \"%s\" type mpegvideo alias gtagetaway", g_audioPath);
    cmd[sizeof(cmd) - 1] = 0;
    if (!Mci(cmd)) return;
    g_audioOpen = true;
    int vol = g_cfg.audioVolume;
    if (vol < 0)
    {
        vol = GetGameSfxPercent();
        if (vol < 0) vol = 100;      // nao deu para ler o SFX do jogo: volume maximo
    }
    _snprintf(cmd, sizeof(cmd) - 1, "setaudio gtagetaway volume to %d", vol * 10);
    Mci(cmd, false);
    if (Mci("play gtagetaway"))
        Log("audio: tocando (volume %d%%).", vol);
}

static DWORD WINAPI AudioThreadProc(LPVOID)
{
    HMODULE mm = LoadLibraryA("winmm.dll");
    if (mm)
    {
        g_mciSend = (mciSendStringA_t)GetProcAddress(mm, "mciSendStringA");
        g_mciErr  = (mciGetErrorStringA_t)GetProcAddress(mm, "mciGetErrorStringA");
    }
    g_audioReady = g_mciSend != NULL;
    if (!g_audioReady)
    {
        Log("audio: ERRO: winmm.dll indisponivel.");
        return 0;
    }
    // aquecimento: a primeira abertura de um mp3 pelo MCI e lenta (carrega os codecs); faz isso agora, uma vez
    {
        char cmd[MAX_PATH + 64];
        _snprintf(cmd, sizeof(cmd) - 1, "open \"%s\" type mpegvideo alias gtagetaway", g_audioPath);
        cmd[sizeof(cmd) - 1] = 0;
        if (Mci(cmd, false))
            Mci("close gtagetaway", false);
    }
    for (;;)
    {
        WaitForSingleObject(g_audioEvent, INFINITE);
        LONG c = InterlockedExchange(&g_audioCmd, 0);
        if (c == 1) DoStartAudio();
        else if (c == 2) DoStopAudio();
    }
    return 0;
}

// chamadas leves (so sinalizam o thread de audio)
static void StartAudio()
{
    if (!g_cfg.audio || !g_audioThread) return;
    InterlockedExchange(&g_audioCmd, 1);
    SetEvent(g_audioEvent);
}

static void StopAudio()
{
    if (!g_audioThread) return;
    InterlockedExchange(&g_audioCmd, 2);
    SetEvent(g_audioEvent);
}

static void FinishSplash(const char* why)
{
    __try { ((VoidFn_t)ADDR_PAUSE_END)(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    StopAudio();
    if (g_splashOk && g_usedCustom)
    {
        // A splash personalizada vale so para este mod: devolve ao jogo a splash normal (padrao splash1), que ele
        // usa nas telas de carregamento das cutscenes de missao.
        void* spr = NULL;
        __try { spr = ((LoadSplashFn_t)ADDR_LOADSPLASH)(g_cfg.splash); }
        __except (EXCEPTION_EXECUTE_HANDLER) { spr = NULL; }
        Log("splash '%s' restaurada para o jogo -> %s.", g_cfg.splash, spr ? "ok" : "FALHOU");
    }
    // O jogo desenha a splash carregada na tela de carregamento da cutscene; se descarregarmos,
    // o sprite fica vazio e aparece tela branca. Por isso so descarrega se KeepSplash=0.
    else if (g_splashOk && !g_cfg.keepSplash)
    {
        __try { ((VoidFn_t)ADDR_DESTROYSPLASH)(); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    }
    g_usedCustom = false;
    g_splashOk = false;
    g_state = ST_IDLE;
    BYTE h = 0, m = 0;
    SafeRead8(ADDR_CLOCK_HOURS, &h);
    SafeRead8(ADDR_CLOCK_MINUTES, &m);
    Log("Tela de splash encerrada (%s); relogio %02u:%02u; jogo despausado.", why, h, m);
}

static bool g_hooksInstalled = false;

// ---------------------------------------------------------------- splash personalizada (TXD ao lado do .asi)
// O LoadSplash do jogo carrega "<nome>.txd" da mesma pasta onde estao splash1/2/3.txd. Na inicializacao o mod
// procura o splash1.txd dentro da pasta do jogo e copia o <CustomSplashName>.txd (da pasta do .asi) para la,
// so quando falta ou esta diferente. Nenhuma API de arquivo do jogo e desviada (isso conflitava com o modloader).
static char g_customPath[MAX_PATH] = { 0 };    // origem: ao lado do .asi
static bool g_customAvailable = false;

static bool FindFileRec(const char* dir, const char* name, int depth, char* out)
{
    char pat[MAX_PATH];
    _snprintf(pat, sizeof(pat) - 1, "%s\\*", dir);
    pat[sizeof(pat) - 1] = 0;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    if (h == INVALID_HANDLE_VALUE)
        return false;
    bool found = false;
    do
    {
        if (!strcmp(fd.cFileName, ".") || !strcmp(fd.cFileName, ".."))
            continue;
        char full[MAX_PATH];
        _snprintf(full, sizeof(full) - 1, "%s\\%s", dir, fd.cFileName);
        full[sizeof(full) - 1] = 0;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
        {
            if (depth > 0 && _stricmp(fd.cFileName, "modloader") != 0 && _stricmp(fd.cFileName, "movies") != 0 &&
                _stricmp(fd.cFileName, "audio") != 0 && _stricmp(fd.cFileName, "user files") != 0)
                if (FindFileRec(full, name, depth - 1, out)) { found = true; break; }
        }
        else if (_stricmp(fd.cFileName, name) == 0)
        {
            strcpy(out, full);
            found = true;
            break;
        }
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return found;
}

static bool SameSize(const char* a, const char* b)
{
    WIN32_FILE_ATTRIBUTE_DATA x, y;
    if (!GetFileAttributesExA(a, GetFileExInfoStandard, &x) || !GetFileAttributesExA(b, GetFileExInfoStandard, &y))
        return false;
    return x.nFileSizeHigh == y.nFileSizeHigh && x.nFileSizeLow == y.nFileSizeLow;
}

static void PrepareCustomSplash()
{
    char dir[MAX_PATH] = { 0 };
    GetModuleFileNameA(g_hSelf, dir, MAX_PATH);
    char* sl = strrchr(dir, '\\');
    if (sl) sl[1] = 0; else dir[0] = 0;
    _snprintf(g_customPath, sizeof(g_customPath) - 1, "%s%s.txd", dir, g_cfg.customName);

    if (GetFileAttributesA(g_customPath) == INVALID_FILE_ATTRIBUTES)
    {
        Log("splash personalizada: '%s' NAO encontrado; sera usada a splash '%s'.", g_customPath, g_cfg.splash);
        return;
    }

    char game[MAX_PATH] = { 0 };
    GetModuleFileNameA(NULL, game, MAX_PATH);
    char* gs = strrchr(game, '\\');
    if (gs) *gs = 0;

    char ref[MAX_PATH] = { 0 };
    char want[64];
    _snprintf(want, sizeof(want) - 1, "%s.txd", g_cfg.splash);          // splash1.txd: mostra onde o jogo guarda as splashes
    if (!FindFileRec(game, want, 3, ref) && !FindFileRec(game, "splash1.txd", 3, ref))
    {
        Log("splash personalizada: nao achei '%s' na pasta do jogo; sera usada a splash '%s'.", want, g_cfg.splash);
        return;
    }
    char* rs = strrchr(ref, '\\');
    if (rs) rs[1] = 0;
    char dst[MAX_PATH];
    _snprintf(dst, sizeof(dst) - 1, "%s%s.txd", ref, g_cfg.customName);
    dst[sizeof(dst) - 1] = 0;

    if (GetFileAttributesA(dst) != INVALID_FILE_ATTRIBUTES && SameSize(g_customPath, dst))
    {
        Log("splash personalizada: '%s' ja esta na pasta das splashes (%s).", g_cfg.customName, dst);
        g_customAvailable = true;
        return;
    }
    if (CopyFileA(g_customPath, dst, FALSE))
    {
        Log("splash personalizada: copiado '%s' -> '%s'.", g_customPath, dst);
        g_customAvailable = true;
    }
    else
        Log("splash personalizada: FALHOU ao copiar para '%s' (erro %lu); sera usada a splash '%s'.", dst, (unsigned long)GetLastError(), g_cfg.splash);
}



static void InstallHooks()
{
    g_hooksInstalled = true;
    DWORD t1 = PatchCallSite(ADDR_PRINTNOW_CALL, (void*)HkPrintNow);
    if (t1)
    {
        g_printNowTarget = t1;
        Log("PRINT_NOW (WRONGT1/WRONGT2): call em 0x%08X desviado (destino 0x%08X %s).", (unsigned)ADDR_PRINTNOW_CALL, (unsigned)t1,
            t1 == ADDR_PRINTNOW_FN ? "original" : "OUTRO DESTINO: outro mod mexeu");
    }
    else
        Log("ERRO: call esperado em 0x%08X nao encontrado; o mod NAO vai funcionar.", (unsigned)ADDR_PRINTNOW_CALL);

    DWORD t2 = PatchCallSite(ADDR_DRAWFONTS_CALL, (void*)HkDrawFonts);
    if (t2)
    {
        g_drawFontsTarget = t2;
        Log("Render2dStuff: call em 0x%08X desviado (destino 0x%08X %s).", (unsigned)ADDR_DRAWFONTS_CALL, (unsigned)t2,
            t2 == ADDR_DRAWFONTS_FN ? "original" : "OUTRO DESTINO: outro mod mexeu");
    }
    else
        Log("ERRO: call esperado em 0x%08X nao encontrado; a tela de splash nao sera desenhada.", (unsigned)ADDR_DRAWFONTS_CALL);
}

// chamado a cada PeekMessage do jogo (thread principal, fora da renderizacao)
static void Tick(void);

// Diagnostico de travadas: registra no log qualquer chamada do mod que demore mais de 4 ms (no maximo 20 registros).
static void TimedTick(void)
{
    static LARGE_INTEGER freq = { 0 };
    static int reported = 0;
    if (!freq.QuadPart) QueryPerformanceFrequency(&freq);
    LARGE_INTEGER a, b;
    QueryPerformanceCounter(&a);
    Tick();
    QueryPerformanceCounter(&b);
    double ms = (double)(b.QuadPart - a.QuadPart) * 1000.0 / (double)freq.QuadPart;
    if (ms > 4.0 && reported < 20)
    {
        reported++;
        Log("DIAGNOSTICO: o tick do mod demorou %.1f ms (estado=%d).", ms, (int)g_state);
    }
}

static void Tick(void)
{
    if (!g_hooksInstalled)
    {
        Log("hook ativo: primeiro tick (o jogo esta chamando PeekMessage).");
        ToWide(g_cfg.text1, g_wtext1, 128);
        ToWide(g_cfg.text2, g_wtext2, 128);
        Log("[Settings] Enabled=%d ShowText=%d Text1='%s' Text2='%s' Seconds=%.2f Splash=%s Target=%02d:%02d MikeLips=%d(%02d:%02d)", g_cfg.enabled, g_cfg.showText, g_cfg.text1, g_cfg.text2, g_cfg.seconds,
            g_cfg.splash, g_cfg.hour, g_cfg.minute, g_cfg.mikeEnabled, g_cfg.mikeHour, g_cfg.mikeMinute);
        Log("[Build] v5 (Getaway + Mike Lips' Last Lunch; audio em thread + diagnostico de travadas). [Text] Shadow=%d RightEdge=%.1f Line1Shift=%.2f Line2Shift=%.2f Fade=%d FadeSeconds=%.2f", g_cfg.shadow, g_cfg.textX, g_cfg.shift1, g_cfg.shift2, g_cfg.fade, g_cfg.fadeSec);
        InstallHooks();
    }
    if (g_state == ST_IDLE)
        return;

    DWORD now = GetTickCount();
    DWORD gs = 0;
    SafeRead32(ADDR_GAME_STATE, &gs);

    if (g_state == ST_PENDING)
    {
        // 1) carrega a tela de splash (mesma rotina que o jogo usa ao trocar de ilha)
        void* spr = NULL;
        const char* splashName = g_cfg.splash;
        if (g_customAvailable)
        {
            splashName = g_cfg.customName;
        }
        __try { spr = ((LoadSplashFn_t)ADDR_LOADSPLASH)(splashName); }
        __except (EXCEPTION_EXECUTE_HANDLER) { spr = NULL; }
        g_splashOk = spr != NULL;
        g_loggedDraw = false;
        g_usedCustom = g_customAvailable && g_splashOk;
        Log("LoadSplash('%s'%s) -> %s (0x%08X).", splashName, g_customAvailable ? ", personalizada" : "", g_splashOk ? "ok" : "FALHOU", (unsigned)(DWORD_PTR)spr);

        // 2) relogio para o horario da missao
        __try { ((ClockFn_t)ADDR_SETCLOCK)(g_targetHour, g_targetMinute); } __except (EXCEPTION_EXECUTE_HANDLER) {}

        // 3) pausa: o script e o mundo ficam parados enquanto a tela aparece
        __try { ((VoidFn_t)ADDR_PAUSE_START)(); } __except (EXCEPTION_EXECUTE_HANDLER) {}

        g_stateTick = now;
        g_state = ST_ACTIVE;
        StartAudio();
        Log("Relogio ajustado para %02d:%02d; jogo pausado; splash por %.2f s (total com fades: %.2f s).", g_targetHour, g_targetMinute, g_cfg.seconds, TotalMs() / 1000.0f);
        return;
    }

    if (g_state == ST_ACTIVE)
    {
        if (gs != 9)
        {
            FinishSplash("o jogo saiu do estado de jogo");
            return;
        }
        if ((int)(now - g_stateTick) >= (int)TotalMs())
            FinishSplash("tempo cumprido");
    }
}

// ---------------------------------------------------------------- IAT: PeekMessage
typedef BOOL (WINAPI* PeekMessageA_t)(LPMSG, HWND, UINT, UINT, UINT);
typedef BOOL (WINAPI* PeekMessageW_t)(LPMSG, HWND, UINT, UINT, UINT);
static PeekMessageA_t oPeekMessageA = NULL;
static PeekMessageW_t oPeekMessageW = NULL;

// Dois mods (ou mais) podem desviar o mesmo PeekMessage; o segundo da fila e chamado pelo primeiro (e nao pelo exe),
// entao o filtro "chamador esta no exe" o deixava sem ticks. O filtro agora e a thread principal do jogo.
static DWORD g_mainThread = 0;
static bool CallerIsExe(void*)
{
    return g_mainThread != 0 && GetCurrentThreadId() == g_mainThread;
}

static BOOL WINAPI hkPeekMessageA(LPMSG msg, HWND wnd, UINT fmin, UINT fmax, UINT remove)
{
    void* ra = _ReturnAddress();
    BOOL r = oPeekMessageA(msg, wnd, fmin, fmax, remove);
    if (CallerIsExe(ra))
        TimedTick();
    return r;
}

static BOOL WINAPI hkPeekMessageW(LPMSG msg, HWND wnd, UINT fmin, UINT fmax, UINT remove)
{
    void* ra = _ReturnAddress();
    BOOL r = oPeekMessageW(msg, wnd, fmin, fmax, remove);
    if (CallerIsExe(ra))
        TimedTick();
    return r;
}

static bool HookImport(HMODULE mod, const char* dllName, const char* funcName, void* hook, void** orig)
{
    BYTE* base = (BYTE*)mod;
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    IMAGE_DATA_DIRECTORY dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress)
        return false;

    FARPROC target = GetProcAddress(GetModuleHandleA(dllName), funcName);
    bool done = false;

    for (IMAGE_IMPORT_DESCRIPTOR* d = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); d->Name; ++d)
    {
        IMAGE_THUNK_DATA* ft  = (IMAGE_THUNK_DATA*)(base + d->FirstThunk);
        IMAGE_THUNK_DATA* oft = d->OriginalFirstThunk ? (IMAGE_THUNK_DATA*)(base + d->OriginalFirstThunk) : NULL;

        for (int i = 0; ft[i].u1.Function; i++)
        {
            bool match = false;
            if (oft && !(oft[i].u1.Ordinal & IMAGE_ORDINAL_FLAG))
            {
                IMAGE_IMPORT_BY_NAME* ibn = (IMAGE_IMPORT_BY_NAME*)(base + oft[i].u1.AddressOfData);
                match = (strcmp((const char*)ibn->Name, funcName) == 0);
            }
            else if (target)
            {
                match = ((void*)ft[i].u1.Function == (void*)target);
            }
            if (!match)
                continue;

            DWORD old = 0;
            if (!VirtualProtect(&ft[i].u1.Function, sizeof(void*), PAGE_READWRITE, &old))
            {
                Log("ERRO: VirtualProtect falhou na IAT de %s (erro %lu)", funcName, (unsigned long)GetLastError());
                continue;
            }
            *orig = (void*)ft[i].u1.Function;
            ft[i].u1.Function = (DWORD_PTR)hook;
            VirtualProtect(&ft[i].u1.Function, sizeof(void*), old, &old);
            Log("hook instalado na IAT: %s", funcName);
            done = true;
        }
    }
    return done;
}

static void Init()
{
    g_t0 = GetTickCount();
    g_mainThread = GetCurrentThreadId();   // o DllMain roda na thread que carrega os .asi: a principal do jogo
    BuildPaths();
    LoadConfig();

    BYTE* base = (BYTE*)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER* dos = (IMAGE_DOS_HEADER*)base;
    IMAGE_NT_HEADERS* nt = (IMAGE_NT_HEADERS*)(base + dos->e_lfanew);
    g_exeBase = (DWORD)(DWORD_PTR)base;
    g_exeSize = nt->OptionalHeader.SizeOfImage;

    if (g_cfg.log)
    {
        FILE* f = fopen(g_logPath, "w");
        if (f) fclose(f);
        SYSTEMTIME st;
        GetLocalTime(&st);
        Log("=== GTA3GetawayTime.asi iniciado em %04d-%02d-%02d %02d:%02d:%02d ===", st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
        Log("exe: EntryPointRVA=0x%X %s", (unsigned)nt->OptionalHeader.AddressOfEntryPoint,
            nt->OptionalHeader.AddressOfEntryPoint == EXE_ENTRY_RVA ? "(gta3.exe 1.0 confere)" : "(ATENCAO: nao parece o gta3.exe 1.0)");
        Log("log: %s", g_logPath);
        Log("ini: %s (%s)", g_iniPath, GetFileAttributesA(g_iniPath) == INVALID_FILE_ATTRIBUTES ? "NAO ENCONTRADO - usando valores padrao" : "ok");
    }

    if (nt->OptionalHeader.AddressOfEntryPoint != EXE_ENTRY_RVA)
    {
        Log("Executavel diferente do gta3.exe 1.0: o mod NAO foi ativado.");
        return;
    }

    HMODULE exe = GetModuleHandleA(NULL);

    if (g_cfg.customSplash)
        PrepareCustomSplash();
    if (g_cfg.audio)
        PrepareAudio();

    bool a = HookImport(exe, "user32.dll", "PeekMessageA", (void*)hkPeekMessageA, (void**)&oPeekMessageA);
    bool w = HookImport(exe, "user32.dll", "PeekMessageW", (void*)hkPeekMessageW, (void**)&oPeekMessageW);
    if (!a && !w)
        Log("ERRO: PeekMessageA/W nao encontrados na IAT do executavel. O mod NAO vai receber ticks.");
    else
        Log("inicializacao concluida. Aguardando o jogo chamar PeekMessage...");
}

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH)
    {
        g_hSelf = hModule;
        DisableThreadLibraryCalls(hModule);
        Init();
    }
    return TRUE;
}
