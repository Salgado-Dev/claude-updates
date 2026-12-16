// src/overlay/ui.cpp
#include "ui.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include <windows.h>

#include "binds.hpp"

namespace ui {

ImFont* font_micro = nullptr;
ImFont* font_small = nullptr;
ImFont* font_body  = nullptr;
ImFont* font_med   = nullptr;
ImFont* font_big   = nullptr;

std::string filter;

namespace {

int  g_visible_sections = 0;
int* g_key_capture      = nullptr;   // row that is waiting for a key
bool g_key_release_wait = false;     // the click that opened it is still down

bool icontains(const char* hay, const char* needle) {
    if (!hay || !needle || !*needle) return true;

    const std::size_t nh = std::strlen(hay);
    const std::size_t nn = std::strlen(needle);
    if (nn > nh) return false;

    for (std::size_t i = 0; i + nn <= nh; ++i) {
        std::size_t k = 0;
        for (; k < nn; ++k) {
            const unsigned char a = static_cast<unsigned char>(hay[i + k]);
            const unsigned char b = static_cast<unsigned char>(needle[k]);
            if (static_cast<char>(std::tolower(a)) != static_cast<char>(std::tolower(b)))
                break;
        }
        if (k == nn) return true;
    }
    return false;
}

void tooltip(const char* tip) {
    if (!tip || !*tip) return;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(11.f, 8.f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ImGui::ColorConvertU32ToFloat4(
        IM_COL32(18, 21, 30, 252)));
    ImGui::SetTooltip("%s", tip);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
}

// The base of every row: opaque card, hairline border, hover lift. A widget
// never invents its own surface — it asks for this one, so every control in the
// menu sits on the same plane.
void row_surface(ImDrawList* dl, ImVec2 p, float w, float h, float hover,
                 float on, float radius = kRadius) {
    const ImVec2 e(p.x + w, p.y + h);

    dl->AddRectFilled(p, e, lerp_col(c_card, c_card_hi, hover), radius);

    ImU32 border = lerp_col(with_alpha(c_stroke, 0.55f), with_alpha(c_stroke2, 0.95f), hover);
    if (on > 0.01f) border = lerp_col(border, with_alpha(c_accent, 0.28f), 0.60f * on);

    dl->AddRect(p, e, border, radius, 0, 1.f);
}

void row_text(ImDrawList* dl, const ImVec2& p, float h, float x, ImU32 col, const char* s) {
    dl->AddText(ImVec2(p.x + x, p.y + (h - ImGui::GetFontSize()) * 0.5f), col, s);
}

void right_text(ImDrawList* dl, const ImVec2& p, float h, float right_x, ImU32 col,
                const char* s) {
    const ImVec2 ts = ImGui::CalcTextSize(s);
    dl->AddText(ImVec2(right_x - ts.x, p.y + (h - ts.y) * 0.5f), col, s);
}

void caret(ImDrawList* dl, ImVec2 c, ImU32 col) {
    dl->AddLine({ c.x - 4.f, c.y - 2.f }, { c.x, c.y + 2.f }, col, 1.4f);
    dl->AddLine({ c.x, c.y + 2.f }, { c.x + 4.f, c.y - 2.f }, col, 1.4f);
}

// A key-cap: the bind readout beside a switch, and the capture prompt. Drawn on
// the small font so three characters still read at a glance.
void keycap(ImDrawList* dl, float right_x, float cy, const char* text, ImU32 fg,
            ImU32 edge, float min_w = 26.f) {
    ImGui::PushFont(font_micro);
    const float tw = ImGui::CalcTextSize(text).x;
    const float h  = 19.f;
    const float w  = std::max(min_w, tw + 13.f);
    const float x0 = right_x - w;
    const float y0 = cy - h * 0.5f;

    dl->AddRectFilled(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), IM_COL32(9, 11, 16, 200), 5.f);
    dl->AddRect(ImVec2(x0, y0), ImVec2(x0 + w, y0 + h), edge, 5.f, 0, 1.f);
    dl->AddText(ImVec2(x0 + (w - tw) * 0.5f, y0 + (h - ImGui::GetFontSize()) * 0.5f), fg, text);
    ImGui::PopFont();
}

// Glyphs drawn from primitives. No icon font, no atlas cost, and the whole set
// shares one 26px box so the sidebar rows line up without per-icon nudging.
void draw_icon(ImDrawList* dl, int icon, ImVec2 c, ImU32 col, float scale) {
    const float s = 13.f * scale;

    switch (icon) {
        case 0: {  // crosshair
            dl->AddCircle(c, s * 0.44f, col, 18, 1.3f);
            dl->AddCircleFilled(c, 1.2f, col);
            dl->AddLine({ c.x - s * 0.64f, c.y }, { c.x - s * 0.32f, c.y }, col, 1.3f);
            dl->AddLine({ c.x + s * 0.32f, c.y }, { c.x + s * 0.64f, c.y }, col, 1.3f);
            dl->AddLine({ c.x, c.y - s * 0.64f }, { c.x, c.y - s * 0.32f }, col, 1.3f);
            dl->AddLine({ c.x, c.y + s * 0.32f }, { c.x, c.y + s * 0.64f }, col, 1.3f);
            break;
        }
        case 1: {  // eye
            // Both beziers share the two corners; the path has to be seeded with
            // the left corner or the first curve reads an empty path buffer.
            dl->PathClear();
            dl->PathLineTo({ c.x - s * 0.64f, c.y });
            dl->PathBezierQuadraticCurveTo({ c.x, c.y - s * 0.64f },
                                           { c.x + s * 0.64f, c.y }, 16);
            dl->PathBezierQuadraticCurveTo({ c.x, c.y + s * 0.64f },
                                           { c.x - s * 0.64f, c.y }, 16);
            dl->PathStroke(col, ImDrawFlags_Closed, 1.3f);
            dl->AddCircleFilled(c, s * 0.21f, col);
            break;
        }
        case 2: {  // movement chevrons
            for (int i = 0; i < 2; ++i) {
                const float y = c.y - 4.f + static_cast<float>(i) * 8.f;
                dl->AddLine({ c.x - s * 0.44f, y + 3.f }, { c.x, y - 3.f }, col, 1.5f);
                dl->AddLine({ c.x, y - 3.f }, { c.x + s * 0.44f, y + 3.f }, col, 1.5f);
            }
            break;
        }
        case 3: {  // spray can
            dl->AddRect({ c.x - s * 0.34f, c.y - s * 0.28f },
                        { c.x + s * 0.22f, c.y + s * 0.56f }, col, 2.f, 0, 1.3f);
            dl->AddRectFilled({ c.x - s * 0.20f, c.y - s * 0.52f },
                              { c.x + s * 0.08f, c.y - s * 0.30f }, col, 1.f);
            dl->AddCircleFilled({ c.x + s * 0.48f, c.y - s * 0.34f }, 1.3f, col);
            dl->AddCircleFilled({ c.x + s * 0.62f, c.y - s * 0.08f }, 1.3f, col);
            break;
        }
        case 4: {  // keyboard
            dl->AddRect({ c.x - s * 0.64f, c.y - s * 0.36f },
                        { c.x + s * 0.64f, c.y + s * 0.38f }, col, 3.f, 0, 1.3f);
            for (int i = 0; i < 3; ++i)
                dl->AddCircleFilled({ c.x - s * 0.30f + static_cast<float>(i) * s * 0.30f,
                                      c.y - s * 0.05f }, 1.2f, col);
            dl->AddLine({ c.x - s * 0.30f, c.y + s * 0.20f },
                        { c.x + s * 0.30f, c.y + s * 0.20f }, col, 1.3f);
            break;
        }
        case 5: {  // code
            dl->AddLine({ c.x - s * 0.18f, c.y - s * 0.46f },
                        { c.x - s * 0.60f, c.y }, col, 1.4f);
            dl->AddLine({ c.x - s * 0.60f, c.y },
                        { c.x - s * 0.18f, c.y + s * 0.46f }, col, 1.4f);
            dl->AddLine({ c.x + s * 0.18f, c.y - s * 0.46f },
                        { c.x + s * 0.60f, c.y }, col, 1.4f);
            dl->AddLine({ c.x + s * 0.60f, c.y },
                        { c.x + s * 0.18f, c.y + s * 0.46f }, col, 1.4f);
            break;
        }
        case 6: {  // sliders
            const float xs[3]{ -0.36f, 0.10f, -0.14f };
            for (int i = 0; i < 3; ++i) {
                const float y = c.y - s * 0.42f + static_cast<float>(i) * s * 0.42f;
                dl->AddLine({ c.x - s * 0.60f, y }, { c.x + s * 0.60f, y }, col, 1.3f);
                dl->AddCircleFilled({ c.x + s * xs[i], y }, 2.0f, col);
            }
            break;
        }
        case 7: {  // save / disk
            dl->AddRect({ c.x - s * 0.50f, c.y - s * 0.50f },
                        { c.x + s * 0.50f, c.y + s * 0.50f }, col, 2.f, 0, 1.3f);
            dl->AddRectFilled({ c.x - s * 0.24f, c.y - s * 0.50f },
                              { c.x + s * 0.24f, c.y - s * 0.12f }, col, 1.f);
            break;
        }
        case 8: {  // bolt
            dl->PathClear();
            dl->PathLineTo({ c.x + s * 0.18f, c.y - s * 0.62f });
            dl->PathLineTo({ c.x - s * 0.34f, c.y + s * 0.06f });
            dl->PathLineTo({ c.x - s * 0.02f, c.y + s * 0.06f });
            dl->PathLineTo({ c.x - s * 0.16f, c.y + s * 0.62f });
            dl->PathLineTo({ c.x + s * 0.36f, c.y - s * 0.10f });
            dl->PathLineTo({ c.x + s * 0.04f, c.y - s * 0.10f });
            dl->PathFillConvex(col);
            break;
        }
        case 9: {  // gear
            dl->AddCircle(c, s * 0.52f, col, 16, 1.3f);
            dl->AddCircleFilled(c, s * 0.17f, col, 12);
            for (int i = 0; i < 8; ++i) {
                const float a = static_cast<float>(i) * 6.2831853f / 8.f;
                dl->AddLine(ImVec2(c.x + std::cos(a) * s * 0.54f, c.y + std::sin(a) * s * 0.54f),
                            ImVec2(c.x + std::cos(a) * s * 0.78f, c.y + std::sin(a) * s * 0.78f),
                            col, 1.7f);
            }
            break;
        }
        default: break;
    }
}

// -------------------------------------------------------------- help (portuguese)
// One line per row, written for someone who just installed this thing and has no
// idea what any of it does - which is the whole point of the mode: the label goes
// away and the explanation is the only thing left, so every entry says what the
// control changes, never what it is called.
struct HelpEntry {
    const char* key;
    const char* text;
};

constexpr HelpEntry kHelp[]{
    // sections
    { "ASSIST",        "bloco do aimbot: liga, atira sozinho, time e tecla de mira." },
    { "RECOIL",        "compensação do recuo: o quanto a mira desce contra o padrão da arma." },
    { "TARGETING",     "quem a mira escolhe e como: hitbox, campo de visão, suavidade, distância." },
    { "VISIBILITY",    "checagem de parede e de visão antes de mirar." },
    { "RAGEBOT",       "bloco de HvH: mira e atira sem tecla, com psilent." },
    { "PLAYERS",       "o que é desenhado em cima de cada jogador." },
    { "RANGE",         "alcance e tamanho do desenho." },
    { "LABELS",        "texto e setas em volta do jogador." },
    { "COLOURS",       "a cor de cada elemento do ESP." },
    { "MOVEMENT",      "pulo automático, strafe no ar e salto de beirada." },
    { "TRIGGERBOT",    "atira sozinho quando a mira passa por cima do inimigo." },
    { "SKIN CHANGER",  "troca a skin das armas e das facas." },
    { "BOUND TOGGLES", "cada interruptor com a tecla que o liga de qualquer lugar." },
    { "CONTEXT",       "estado do menu e das teclas." },
    { "HOW IT WORKS",  "como um bind se comporta: clique direito, tecla, pronto." },
    { "REGISTRY",      "id de cada bind e a tecla presa nele." },
    { "SCRIPT",        "caminho do script e os botões de controle." },
    { "SCRIPTS",       "os .lua que estão na pasta." },
    { "LOADED",        "scripts rodando agora." },
    { "RUNTIME",       "estado do motor Lua." },
    { "API",           "as funções que um script pode chamar." },
    { "CONSOLE",       "o que os scripts imprimem e os erros que sobem." },
    { "PRESET",        "salvar, carregar e apagar perfis." },
    { "INTERFACE",     "como a própria interface se comporta." },
    { "SESSION",       "o que está ligado neste momento." },
    { "PERFORMANCE",   "custo do overlay: leituras, cache e tempo por pass." },
    { "FILES",         "as configs gravadas na pasta." },
    { "FILE FORMAT",   "o que vai dentro do arquivo salvo." },

    // aim
    { "Enabled",       "liga ou desliga este módulo." },
    { "Auto fire",     "atira sozinho quando a mira encosta no alvo." },
    { "Fire tolerance", "quantos graus de erro a mira aceita antes de puxar o gatilho." },
    { "Team check",    "ignora os companheiros de time." },
    { "Hold to aim",   "só mira enquanto a tecla estiver apertada." },
    { "Aim key",       "a tecla que segura a mira." },
    { "RCS X",         "compensação do recuo horizontal: 1.0 é tudo." },
    { "RCS Y",         "compensação do recuo vertical: 1.0 é tudo." },
    { "Hitbox",        "o osso do corpo que a mira persegue." },
    { "FOV",           "o campo de visão da mira, em graus, a partir do centro da tela." },
    { "Smooth",        "quanto maior, mais devagar e mais natural a puxada." },
    { "Max distance",  "distância máxima, em unidades, para o alvo valer." },
    { "Min health",    "só mira em quem tem pelo menos essa vida." },
    { "FOV circle",    "desenha o círculo do campo de visão na tela." },
    { "Priority",      "desempate no FOV: menor giro, mais perto ou menos vida." },
    { "Wall gate",     "só mira quando a linha está limpa, conforme o modo do gate." },
    { "Gate",          "como a visão é confirmada: desligado, confirmado, spotted, estrito." },
    { "Visible only",  "joga fora qualquer alvo que não esteja à vista." },
    { "Wallbang",      "permite o tiro através de parede fina." },
    { "Stickiness",    "bônus, em graus, para não trocar de alvo a cada quadro." },
    { "Status",        "o cartão só mostra se o módulo está ligado agora." },
    { "Field of view", "o mesmo FOV do bloco de baixo, só que lido de cima." },
    { "Smoothing",     "o mesmo Smooth do bloco de baixo, só que lido de cima." },
    { "Hitchance",     "a chance mínima que o ragebot exige para atirar." },
    { "PSilent",       "o tiro sai reto e a câmera não se mexe." },

    // rage
    { "PSilent aim",   "o tiro sai no ângulo do alvo e a sua câmera não se mexe." },
    { "Brockall",      "um interruptor: ragebot, auto fire e psilent, sem tecla nenhuma." },
    { "Open targets",  "também pega quem está a descoberto, não só atrás de parede." },
    { "Wall power",    "quanto de dano a bala precisa guardar para atravessar a parede." },
    { "Wall range",    "distância máxima para tentar o tiro através da parede." },
    { "Min damage",    "dano previsto mínimo para o brockall atirar. 105 = só quando mata; 40 = lasca pela quina." },
    { "100% only",     "só atira quando o cone de spread inteiro cabe na hitbox e, na parede, quando o dano ainda mata." },
    { "Prefer head",   "prioriza a cabeça quando o dano já basta." },
    { "Force safe",    "não atira se um companheiro estiver perto do alvo." },
    { "Safe radius",   "raio, em unidades, em que um companheiro bloqueia o tiro." },
    { "Min hitchance", "chance mínima de acerto para o ragebot apertar o gatilho." },

    // esp
    { "Boxes",         "caixa em volta do jogador." },
    { "Corner box",    "caixa só com os cantos, sem as laterais." },
    { "Filled box",    "caixa preenchida com uma cor transparente." },
    { "Skeleton",      "liga o desenho dos ossos." },
    { "Head dot",      "ponto na cabeça do jogador." },
    { "Health bar",    "barra de vida ao lado da caixa." },
    { "Health text",   "o número da vida escrito na barra." },
    { "Armor bar",     "barra de colete." },
    { "Damage crosshair", "embaixo da mira: o dano que a arma faria no inimigo sob ela e a hitbox acertada. só aparece mirando num inimigo." },
    { "Box padding",   "quanto a caixa cresce em volta do corpo." },
    { "Name",          "mostra o nick do jogador." },
    { "Weapon",        "mostra a arma na mão dele." },
    { "Distance",      "mostra a distância até você." },
    { "Flags",         "mostra o estado: mirando, recarregando, no ar." },
    { "Offscreen arrows", "seta apontando para quem está fora da tela." },

    // movement / trigger
    { "Bunny hop",     "pula sozinho ao encostar no chão." },
    { "Auto strafe",   "gira no ar para ganhar velocidade." },
    { "Edge jump",     "pula quando chega na beirada de uma plataforma." },
    { "Hold jump key", "só pula com a tecla apertada." },
    { "Jump key",      "a tecla usada pelo bunny hop." },
    { "Strafe gain",   "quanto o strafe ajuda a ganhar velocidade." },
    { "Hold to fire",  "só dispara com a tecla apertada." },
    { "Fire key",      "a tecla que arma o triggerbot." },
    { "Head only",     "só dispara se a mira estiver na cabeça." },
    { "Scoped only",   "só dispara com a sniper no zoom." },
    { "Delay",         "espera, em milissegundos, antes de atirar." },
    { "Jitter",        "variação aleatória no atraso, em milissegundos." },

    // skins
    { "Rarity",        "filtra a lista de skins pela raridade." },
    { "Setup",         "ajusta o desgaste, a semente e o StatTrak usados nas skins." },
    { "Clear all",     "limpa todas as skins aplicadas." },
    { "Wear",          "desgaste: 0 é nova, 1 é destruída." },
    { "Seed",          "semente do padrão; muda o desenho da skin." },
    { "StatTrak",      "contador de kills gravado na arma (-1 desliga)." },

    // binds
    { "Aim assist",    "liga a mira assistida por tecla, de qualquer lugar." },
    { "Aim auto fire", "liga o disparo automático da mira." },
    { "Ragebot",       "liga o ragebot por tecla." },
    { "Rage auto fire", "liga o disparo automático do ragebot." },
    { "Triggerbot",    "liga o triggerbot por tecla." },
    { "Player ESP",    "liga o ESP dos jogadores." },
    { "Skin changer",  "liga a troca de skins." },
    { "Clear every bind", "apaga todas as teclas registradas." },
    { "Menu key",      "a tecla que abre e fecha o menu." },
    { "Capture",       "se o menu está esperando você apertar uma tecla." },
    { "Registry",      "quantas teclas estão registradas." },

    // lua
    { "Path",          "nome ou caminho do arquivo .lua." },
    { "Load",          "carrega o script digitado." },
    { "Reload",        "recarrega todos os scripts (F5)." },
    { "Unload",        "descarga tudo e mata os timers." },
    { "Open scripts folder", "abre a pasta scripts no explorador." },
    { "folder",        "quantos arquivos a mais ficaram fora da lista." },
    { "State",         "se o motor Lua subiu." },
    { "Scripts",       "quantos scripts estão na memória." },
    { "Last error",    "o último erro do motor Lua." },

    // config
    { "Save",          "grava a config atual com esse nome." },
    { "Delete",        "apaga o arquivo de config." },
    { "Restore defaults", "volta tudo para o padrão de fábrica." },
    { "Sou jumentinho", "cada linha ganha um ? no fim; passe o mouse para ler em português." },
    { "Aimbot",        "o módulo de mira." },
    { "Visuals",       "o módulo visual (ESP)." },
    { "Movement",      "o módulo de movimento." },
    { "Skins",         "o módulo de skins." },
    { "Pass p50 / p99", "tempo mediano e de pico de um pass do overlay." },
    { "Kernel reads",  "leituras por segundo no driver." },
    { "Cache hit",     "porcentagem das leituras resolvidas pelo cache." },
    { "Skeletons",     "quantos esqueletos foram montados no último quadro." },
    { "Folder",        "a pasta onde as configs ficam." },
    { "Schema",        "versão do formato gravado." },
    { "Sections",      "quantas seções o arquivo tem." },
    { "Bound keys",    "quantas teclas estão presas a um bind." },
    { "Encoding",      "a codificação do arquivo." },
    { "Autosave",      "em qual config o autosave está escrevendo." },
};

// The two rows whose label is reused by another widget with a different meaning:
// a colour swatch called "Skeleton" is not the same switch as the one that draws
// the bones, and the config name is not the player name.
constexpr HelpEntry kHelpColour[]{
    { "Enemy",    "cor do inimigo." },
    { "Team",     "cor do companheiro de time." },
    { "Downed",   "cor de quem está caído." },
    { "Skeleton", "cor dos ossos." },
    { "Visible",  "cor de quem está à vista." },
    { "Aim",      "cor do alvo que a mira está perseguindo." },
};

constexpr HelpEntry kHelpField[]{
    { "Name", "nome do arquivo de config, sem o .json." },
};

template <std::size_t N>
const char* find_help(const HelpEntry (&table)[N], const char* key) {
    if (!key) return nullptr;

    for (const HelpEntry& e : table) {
        if (_stricmp(e.key, key) == 0) return e.text;
    }
    return nullptr;
}

} // namespace

bool g_donkey = false;

const char* shown(const char* label) {
    if (!g_donkey || !label) return label;

    // The name stays and the "?" goes on the end of it: the mode is a question
    // about the row, not a replacement for its name. Four buffers rotate so two
    // widgets can hold their text at once without stepping on each other; the
    // draw list copies the glyphs on AddText, so a later call cannot rewrite a
    // row that is already painted.
    static char buf[4][192];
    static int  slot = 0;

    char* out = buf[slot];
    slot = (slot + 1) % 4;

    std::snprintf(out, sizeof(buf[0]), "%s ?", label);
    return out;
}

const char* explain(const char* label, const char* tip) {
    if (!g_donkey) return tip;

    const char* h = find_help(kHelp, label);
    return h ? h : tip;
}

namespace {

const char* explain_colour(const char* label, const char* tip) {
    if (!g_donkey) return tip;

    const char* h = find_help(kHelpColour, label);
    return h ? h : explain(label, tip);
}

const char* explain_field(const char* label, const char* tip) {
    if (!g_donkey) return tip;

    const char* h = find_help(kHelpField, label);
    return h ? h : explain(label, tip);
}

} // namespace

// ---------------------------------------------------------------- colour math

ImU32 with_alpha(ImU32 c, float a) {
    a = std::clamp(a, 0.f, 1.f);
    const ImU32 alpha = static_cast<ImU32>(a * 255.f + 0.5f);
    return (c & 0x00FFFFFFu) | (alpha << IM_COL32_A_SHIFT);
}

ImU32 lerp_col(ImU32 a, ImU32 b, float t) {
    t = std::clamp(t, 0.f, 1.f);
    const float ar = static_cast<float>((a >> IM_COL32_R_SHIFT) & 0xFF);
    const float ag = static_cast<float>((a >> IM_COL32_G_SHIFT) & 0xFF);
    const float ab = static_cast<float>((a >> IM_COL32_B_SHIFT) & 0xFF);
    const float aa = static_cast<float>((a >> IM_COL32_A_SHIFT) & 0xFF);

    const float br = static_cast<float>((b >> IM_COL32_R_SHIFT) & 0xFF);
    const float bg = static_cast<float>((b >> IM_COL32_G_SHIFT) & 0xFF);
    const float bb = static_cast<float>((b >> IM_COL32_B_SHIFT) & 0xFF);
    const float ba = static_cast<float>((b >> IM_COL32_A_SHIFT) & 0xFF);

    return IM_COL32(
        static_cast<int>(ar + (br - ar) * t),
        static_cast<int>(ag + (bg - ag) * t),
        static_cast<int>(ab + (bb - ab) * t),
        static_cast<int>(aa + (ba - aa) * t));
}

// ---------------------------------------------------------------- fonts/style

void load_fonts() {
    ImGuiIO& io = ImGui::GetIO();

    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const std::filesystem::path dir  = std::filesystem::path(exe).parent_path();
    const std::filesystem::path file = dir / "res" / "ui.ttf";

    if (std::filesystem::exists(file)) {
        ImFontConfig cfg;
        cfg.OversampleH = 2;
        cfg.OversampleV = 2;
        cfg.PixelSnapH  = true;

        const std::string path = file.string();

        font_micro = io.Fonts->AddFontFromFileTTF(path.c_str(), 10.5f, &cfg);
        font_small = io.Fonts->AddFontFromFileTTF(path.c_str(), 12.5f, &cfg);
        font_body  = io.Fonts->AddFontFromFileTTF(path.c_str(), 15.0f, &cfg);
        font_med   = io.Fonts->AddFontFromFileTTF(path.c_str(), 18.0f, &cfg);
        font_big   = io.Fonts->AddFontFromFileTTF(path.c_str(), 24.0f, &cfg);
    }

    if (!font_body)  font_body  = io.Fonts->AddFontDefault();
    if (!font_small) font_small = font_body;
    if (!font_micro) font_micro = font_small;
    if (!font_med)   font_med   = font_body;
    if (!font_big)   font_big   = font_med;

    io.FontDefault = font_body;
}

void apply_style() {
    ImGuiStyle& s = ImGui::GetStyle();

    s.WindowPadding     = ImVec2(12.f, 12.f);
    s.FramePadding      = ImVec2(10.f, 6.f);
    s.ItemSpacing       = ImVec2(8.f, 4.f);
    s.ItemInnerSpacing  = ImVec2(6.f, 5.f);
    s.CellPadding       = ImVec2(6.f, 3.f);
    s.IndentSpacing     = 16.f;
    s.ScrollbarSize     = 6.f;
    s.GrabMinSize       = 10.f;

    s.WindowRounding    = 12.f;
    s.ChildRounding     = 10.f;
    s.FrameRounding     = 7.f;
    s.PopupRounding     = 10.f;
    s.ScrollbarRounding = 3.f;
    s.GrabRounding      = 5.f;
    s.TabRounding       = 7.f;

    s.WindowBorderSize  = 0.f;
    s.ChildBorderSize   = 0.f;
    s.FrameBorderSize   = 0.f;
    s.PopupBorderSize   = 1.f;

    s.WindowTitleAlign  = ImVec2(0.f, 0.5f);
    s.SelectableTextAlign = ImVec2(0.f, 0.5f);

    ImVec4* c = s.Colors;
    c[ImGuiCol_Text]                 = ImColor(c_text);
    c[ImGuiCol_TextDisabled]         = ImColor(c_faint);
    c[ImGuiCol_WindowBg]             = ImColor(c_bg);
    c[ImGuiCol_ChildBg]              = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_PopupBg]              = ImColor(IM_COL32(18, 18, 18, 252));
    c[ImGuiCol_Border]               = ImColor(c_stroke2);
    c[ImGuiCol_BorderShadow]         = ImVec4(0.f, 0.f, 0.f, 0.f);

    c[ImGuiCol_FrameBg]              = ImColor(IM_COL32(24, 24, 24, 255));
    c[ImGuiCol_FrameBgHovered]       = ImColor(IM_COL32(32, 32, 32, 255));
    c[ImGuiCol_FrameBgActive]        = ImColor(IM_COL32(38, 38, 38, 255));

    c[ImGuiCol_TitleBg]              = ImColor(c_panel);
    c[ImGuiCol_TitleBgActive]        = ImColor(c_panel);
    c[ImGuiCol_TitleBgCollapsed]     = ImColor(c_panel);
    c[ImGuiCol_MenuBarBg]            = ImColor(c_panel);

    c[ImGuiCol_ScrollbarBg]          = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_ScrollbarGrab]        = ImColor(with_alpha(c_stroke2, 0.9f));
    c[ImGuiCol_ScrollbarGrabHovered] = ImColor(c_dim);
    c[ImGuiCol_ScrollbarGrabActive]  = ImColor(c_accent);
    c[ImGuiCol_CheckMark]            = ImColor(c_accent);
    c[ImGuiCol_SliderGrab]           = ImColor(c_accent);
    c[ImGuiCol_SliderGrabActive]     = ImColor(c_accent2);

    c[ImGuiCol_Button]               = ImColor(c_card);
    c[ImGuiCol_ButtonHovered]        = ImColor(c_card_hi);
    c[ImGuiCol_ButtonActive]         = ImColor(c_track);

    c[ImGuiCol_Header]               = ImColor(with_alpha(c_accent, 0.16f));
    c[ImGuiCol_HeaderHovered]        = ImColor(with_alpha(c_accent, 0.24f));
    c[ImGuiCol_HeaderActive]         = ImColor(with_alpha(c_accent, 0.32f));

    c[ImGuiCol_Separator]            = ImColor(c_stroke);
    c[ImGuiCol_SeparatorHovered]     = ImColor(c_accent);
    c[ImGuiCol_SeparatorActive]      = ImColor(c_accent2);

    c[ImGuiCol_ResizeGrip]           = ImVec4(0.f, 0.f, 0.f, 0.f);
    c[ImGuiCol_ResizeGripHovered]    = ImColor(with_alpha(c_accent, 0.4f));
    c[ImGuiCol_ResizeGripActive]     = ImColor(c_accent);

    c[ImGuiCol_Tab]                  = ImColor(c_panel);
    c[ImGuiCol_TabHovered]           = ImColor(c_card_hi);
    c[ImGuiCol_TabSelected]          = ImColor(c_card);
    c[ImGuiCol_TabDimmed]            = ImColor(c_panel);
    c[ImGuiCol_TabDimmedSelected]    = ImColor(c_card);

    c[ImGuiCol_TextSelectedBg]       = ImColor(with_alpha(c_accent, 0.32f));
    c[ImGuiCol_DragDropTarget]       = ImColor(c_accent);
    c[ImGuiCol_NavHighlight]         = ImColor(c_accent);
    c[ImGuiCol_NavWindowingHighlight]= ImColor(c_accent);
    c[ImGuiCol_NavWindowingDimBg]    = ImColor(IM_COL32(0, 0, 0, 120));
    c[ImGuiCol_ModalWindowDimBg]     = ImColor(IM_COL32(0, 0, 0, 150));
}

// ---------------------------------------------------------------- animations

float anim(ImGuiID id, bool on, float speed) {
    ImGuiStorage* st = ImGui::GetStateStorage();
    float* v = st->GetFloatRef(id, on ? 1.f : 0.f);
    if (!v) return on ? 1.f : 0.f;

    const float target = on ? 1.f : 0.f;
    const float dt     = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
    const float step   = 1.f - std::exp(-dt * speed);

    *v += (target - *v) * step;
    if (std::fabs(target - *v) < 0.002f) *v = target;
    return *v;
}

// ---------------------------------------------------------------- filtering

bool filter_matches(const char* title, const char* keys) {
    if (filter.empty()) return true;
    return icontains(title, filter.c_str()) || icontains(keys, filter.c_str());
}

void begin_page() {
    g_visible_sections = 0;
}

int sections_visible() {
    return g_visible_sections;
}

// -------------------------------------------------------------------- layout

void gap(float px) {
    ImGui::Dummy(ImVec2(1.f, px));
}

void rule() {
    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::Dummy(ImVec2(w, 9.f));
    ImGui::GetWindowDrawList()->AddLine(ImVec2(p.x, p.y + 4.f),
                                        ImVec2(p.x + w, p.y + 4.f),
                                        with_alpha(c_stroke, 0.8f), 1.f);
}

// ------------------------------------------------------------------ sections

bool section(const char* title, const char* keys) {
    if (!filter_matches(title, keys)) return false;
    ++g_visible_sections;

    ImGui::Dummy(ImVec2(1.f, 3.f));

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImDrawList* dl = ImGui::GetWindowDrawList();

    char num[8]{};
    std::snprintf(num, sizeof(num), "%02d", g_visible_sections);

    // The section keeps its number so the page still has a spine; only the name
    // goes away in donkey mode, and the filter still reads the real title.
    const char* label = shown(title);

    ImGui::PushFont(font_micro);
    const float fs = ImGui::GetFontSize();

    dl->AddText(ImVec2(p.x, p.y + 1.f), with_alpha(c_accent, 0.85f), num);

    const float nx = p.x + ImGui::CalcTextSize(num).x + 10.f;
    dl->AddText(ImVec2(nx, p.y + 1.f), c_dim, label);

    const float tx = nx + ImGui::CalcTextSize(label).x + 12.f;
    const float ly = p.y + 1.f + fs * 0.55f;

    if (tx < p.x + w - 4.f) {
        dl->AddLine(ImVec2(tx, ly), ImVec2(p.x + w, ly),
                    with_alpha(c_stroke, 0.85f), 1.f);
    }

    ImGui::PopFont();

    ImGui::Dummy(ImVec2(w, 10.f));

    if (g_donkey && ImGui::IsItemHovered()) tooltip(explain(title, nullptr));

    return true;
}

void hint(const char* text) {
    if (!text || !*text) return;

    ImGui::PushFont(font_small);
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4(c_dim));
    ImGui::Indent(2.f);

    // Wrap position is a window-local x, not a width: cursor after the indent
    // plus the remaining room is the only form that holds inside table cells.
    const float wrap = ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - 8.f;
    ImGui::PushTextWrapPos(wrap);
    ImGui::TextWrapped("%s", text);
    ImGui::PopTextWrapPos();

    ImGui::Unindent(2.f);
    ImGui::PopStyleColor();
    ImGui::PopFont();
}

void tag(const char* text, ImU32 col) {
    if (!text) return;

    ImGui::PushFont(font_micro);

    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 p  = ImGui::GetCursorScreenPos();
    const float  h  = 18.f;
    const float  w  = ts.x + 16.f;

    ImGui::Dummy(ImVec2(w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), with_alpha(col, 0.13f), h * 0.5f);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), with_alpha(col, 0.28f), h * 0.5f, 0, 1.f);
    dl->AddText(ImVec2(p.x + 8.f, p.y + (h - ts.y) * 0.5f), col, text);

    ImGui::PopFont();
}

void icon(int id, ImVec2 center, ImU32 col, float scale) {
    draw_icon(ImGui::GetWindowDrawList(), id, center, col, scale);
}

void stat_card(const char* label, const char* value, float w, ImU32 col) {
    if (w <= 1.f) return;

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  h = 54.f;
    const ImVec2 e(p.x + w, p.y + h);

    ImGui::Dummy(ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, e, c_card, kCard - 2.f);
    dl->AddRect(p, e, with_alpha(c_stroke, 0.7f), kCard - 2.f, 0, 1.f);

    dl->PushClipRect(p, e, true);

    ImGui::PushFont(font_micro);
    dl->AddText(ImVec2(p.x + 12.f, p.y + 10.f), c_faint, shown(label));
    ImGui::PopFont();

    ImGui::PushFont(font_med);
    dl->AddText(ImVec2(p.x + 12.f, p.y + 25.f), col, value);
    ImGui::PopFont();

    dl->PopClipRect();

    if (hovered) tooltip(explain(label, nullptr));
}

// ------------------------------------------------------------------- widgets

bool toggle(const char* label, bool* v, const char* bind_id, const char* tip) {
    if (!v) return false;

    ImGui::PushID(v);
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##row", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    const float t = anim(ImGui::GetID("##on"), *v, 16.f);
    const float h = anim(ImGui::GetID("##hover"), hovered, 20.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, kRowH, h, t);

    row_text(dl, p, kRowH, 14.f, lerp_col(c_text2, c_text, t), shown(label));

    const float sx = p.x + w - kSwitchW - 13.f;
    const float sy = p.y + (kRowH - kSwitchH) * 0.5f;
    const float sr = kSwitchH * 0.5f;

    if (bind_id) {
        char buf[40]{};

        if (binds::capturing(bind_id)) {
            std::snprintf(buf, sizeof(buf), "...");
            keycap(dl, sx - 10.f, p.y + kRowH * 0.5f, buf, c_accent,
                   with_alpha(c_accent, 0.55f));
        } else {
            const int k = binds::key_of(bind_id);
            std::snprintf(buf, sizeof(buf), "%s", k ? binds::key_name(k) : "unbound");
            keycap(dl, sx - 10.f, p.y + kRowH * 0.5f, buf,
                   k ? c_text2 : c_faint,
                   k ? with_alpha(c_stroke2, 0.9f) : with_alpha(c_stroke, 0.7f));
        }

        if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right))
            binds::toggle_capture(bind_id);
    }

    if (h > 0.01f) {
        dl->AddRect(ImVec2(sx - 3.f, sy - 3.f),
                    ImVec2(sx + kSwitchW + 3.f, sy + kSwitchH + 3.f),
                    with_alpha(c_accent, 0.18f * h), (kSwitchH + 6.f) * 0.5f, 0, 1.f);
    }

    ImU32 track = lerp_col(c_track, c_accent, t);
    dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + kSwitchW, sy + kSwitchH), track, sr);

    if (t > 0.01f) {
        dl->AddRectFilledMultiColor(ImVec2(sx, sy), ImVec2(sx + kSwitchW, sy + kSwitchH),
                                    with_alpha(c_accent2, 0.34f * t),
                                    with_alpha(c_accent2, 0.10f * t),
                                    with_alpha(c_accent2, 0.10f * t),
                                    with_alpha(c_accent2, 0.34f * t));
    }

    const float kr  = sr - 3.f;
    const float kx  = sx + 3.f + kr + (kSwitchW - 6.f - kr * 2.f) * t;
    const float kcy = sy + sr;

    dl->AddCircleFilled(ImVec2(kx, kcy + 0.8f), kr, IM_COL32(0, 0, 0, 60), 20);

    // Off is a grey puck, not a white one: a bright knob on a dark track reads as
    // already on at a glance, which is the one thing a switch must never do.
    dl->AddCircleFilled(ImVec2(kx, kcy), kr,
                        lerp_col(IM_COL32(146, 155, 174, 255),
                                 IM_COL32(248, 250, 254, 255), t), 20);

    if (hovered) tooltip(explain(label, tip));

    if (clicked) *v = !*v;

    ImGui::PopID();
    ImGui::PopID();
    return clicked;
}

bool slider_float(const char* label, float* v, float lo, float hi,
                  const char* fmt, const char* tip) {
    if (!v || hi <= lo) return false;

    ImGui::PushID(v);
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##slider", ImVec2(w, kSliderH));
    const bool hovered = ImGui::IsItemHovered();
    const bool active  = ImGui::IsItemActive();

    bool changed = false;

    const float x0 = p.x + 15.f;
    const float x1 = p.x + w - 15.f;

    if (active && x1 > x0) {
        const float mx = ImGui::GetIO().MousePos.x;
        const float t  = std::clamp((mx - x0) / (x1 - x0), 0.f, 1.f);
        const float nv = lo + (hi - lo) * t;
        if (nv != *v) { *v = nv; changed = true; }
    }

    const float t   = std::clamp((*v - lo) / (hi - lo), 0.f, 1.f);
    const float hov = anim(ImGui::GetID("##hov"), hovered || active, 20.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, kSliderH, hov, 0.f, kRadius);

    row_text(dl, p, 26.f, 15.f, c_text2, shown(label));

    char buf[48]{};
    std::snprintf(buf, sizeof(buf), fmt, static_cast<double>(*v));

    ImGui::PushFont(font_small);
    const ImVec2 ts = ImGui::CalcTextSize(buf);
    const float  vw = ts.x + 16.f;
    const float  vh = 20.f;
    const ImVec2 v0(x1 - vw, p.y + 8.f);

    dl->AddRectFilled(v0, ImVec2(v0.x + vw, v0.y + vh),
                      active ? with_alpha(c_accent, 0.20f) : with_alpha(c_track, 0.85f),
                      5.f);

    if (active) {
        dl->AddRect(v0, ImVec2(v0.x + vw, v0.y + vh),
                    with_alpha(c_accent, 0.45f), 5.f, 0, 1.f);
    }

    dl->AddText(ImVec2(v0.x + (vw - ts.x) * 0.5f,
                       v0.y + (vh - ImGui::GetFontSize()) * 0.5f),
                active ? c_accent : c_text2, buf);
    ImGui::PopFont();

    const float ty = p.y + 36.f;
    const float th = 5.f;

    dl->AddRectFilled(ImVec2(x0, ty), ImVec2(x1, ty + th), c_track, th * 0.5f);

    const float fx = x0 + (x1 - x0) * t;

    if (t > 0.001f) {
        dl->AddRectFilledMultiColor(ImVec2(x0, ty), ImVec2(fx, ty + th),
                                    c_accent, c_accent2, c_accent2, c_accent);
    }

    if (hov > 0.01f || active) {
        dl->AddCircleFilled(ImVec2(fx, ty + th * 0.5f), 9.5f,
                            with_alpha(c_accent, 0.16f * std::max(hov, active ? 1.f : 0.f)), 24);
    }

    dl->AddCircleFilled(ImVec2(fx, ty + th * 0.5f), active ? 6.f : 5.f,
                        IM_COL32(246, 248, 252, 255), 20);
    dl->AddCircle(ImVec2(fx, ty + th * 0.5f), active ? 6.f : 5.f,
                  with_alpha(c_bg, 0.45f), 20, 1.f);

    if (hovered) tooltip(explain(label, tip));

    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool slider_int(const char* label, int* v, int lo, int hi, const char* tip) {
    if (!v || hi <= lo) return false;

    float f = static_cast<float>(*v);
    const bool changed = slider_float(label, &f, static_cast<float>(lo),
                                      static_cast<float>(hi), "%.0f", tip);
    if (changed) *v = static_cast<int>(std::lround(f));
    return changed;
}

bool combo(const char* label, int* v, const char* const* items, int n,
           const char* tip) {
    if (!v || !items || n <= 0) return false;

    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##combo", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    const float h = anim(ImGui::GetID("##hover"), hovered, 20.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, kRowH, h, 0.f);

    row_text(dl, p, kRowH, 14.f, c_text2, shown(label));

    const int idx = std::clamp(*v, 0, n - 1);
    right_text(dl, p, kRowH, p.x + w - 34.f, c_text, items[idx]);
    caret(dl, ImVec2(p.x + w - 18.f, p.y + kRowH * 0.5f), c_dim);

    if (clicked) ImGui::OpenPopup("##items");

    bool changed = false;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6.f, 6.f));
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.f, 2.f));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.f), ImVec2(w, 340.f));

    if (ImGui::BeginPopup("##items")) {
        const float iw = std::max(w - 12.f, 80.f);

        for (int i = 0; i < n; ++i) {
            const bool sel = (i == *v);

            ImGui::PushStyleColor(ImGuiCol_Text, sel ? c_accent : c_text2);
            if (ImGui::Selectable(items[i], sel, ImGuiSelectableFlags_None,
                                  ImVec2(iw, 28.f))) {
                *v = i;
                changed = true;
                ImGui::CloseCurrentPopup();
            }
            ImGui::PopStyleColor();

            if (sel) ImGui::SetItemDefaultFocus();
        }

        ImGui::EndPopup();
    }

    ImGui::PopStyleVar(2);

    if (hovered) tooltip(explain(label, tip));

    ImGui::PopID();
    return changed;
}

bool segmented(const char* const* items, int n, int* v, float width) {
    if (!items || n <= 0 || !v) return false;

    ImGui::PushID(v);

    constexpr float h     = 32.f;
    constexpr float inset = 3.f;
    constexpr float pad   = 24.f;

    ImGui::PushFont(font_small);

    // Natural width from the labels, so two options read as a switch and seven
    // read as a category bar without either one stretching to fill the page.
    float natural = 0.f;
    for (int i = 0; i < n; ++i) {
        natural += std::max(ImGui::CalcTextSize(items[i]).x + pad, 68.f);
    }

    const float avail = ImGui::GetContentRegionAvail().x;
    const float w     = std::clamp(width > 0.f ? width : natural, 96.f, avail);

    const ImVec2 p = ImGui::GetCursorScreenPos();

    ImGui::InvisibleButton("##seg", ImVec2(w, h));
    const bool hovered = ImGui::IsItemHovered();

    ImDrawList* dl = ImGui::GetWindowDrawList();

    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), c_bg2, kRadius);
    dl->AddRect(p, ImVec2(p.x + w, p.y + h), with_alpha(c_stroke, 0.75f), kRadius, 0, 1.f);

    const float seg_w = (w - inset * 2.f) / static_cast<float>(n);

    float* pos = ImGui::GetStateStorage()->GetFloatRef(
        ImGui::GetID("##segpos"), static_cast<float>(*v));

    const float dt = std::clamp(ImGui::GetIO().DeltaTime, 0.f, 0.1f);
    *pos += (static_cast<float>(*v) - *pos) * (1.f - std::exp(-dt * 20.f));
    if (std::fabs(static_cast<float>(*v) - *pos) < 0.004f) *pos = static_cast<float>(*v);

    const ImVec2 q0(p.x + inset + seg_w * *pos, p.y + inset);
    const ImVec2 q1(q0.x + seg_w, p.y + h - inset);

    dl->AddRectFilled(q0, q1, c_card_hi, kRadius - 2.f);
    dl->AddRectFilledMultiColor(q0, q1,
                                with_alpha(c_accent, 0.16f), with_alpha(c_accent2, 0.06f),
                                with_alpha(c_accent2, 0.06f), with_alpha(c_accent, 0.16f));
    dl->AddRect(q0, q1, with_alpha(c_accent, 0.34f), kRadius - 2.f, 0, 1.f);

    bool changed = false;

    for (int i = 0; i < n; ++i) {
        const ImVec2 sp(p.x + inset + seg_w * static_cast<float>(i), p.y + inset);
        const ImVec2 se(sp.x + seg_w, p.y + h - inset);

        const bool inside = hovered && ImGui::IsMouseHoveringRect(sp, se);

        if (inside && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && *v != i) {
            *v = i;
            changed = true;
        }

        const ImU32 col = i == *v ? c_text : (inside ? c_text2 : c_dim);

        const ImVec2 ts = ImGui::CalcTextSize(items[i]);
        dl->AddText(ImVec2(sp.x + (seg_w - ts.x) * 0.5f,
                           sp.y + (se.y - sp.y - ts.y) * 0.5f), col, items[i]);
    }

    ImGui::PopFont();
    ImGui::PopID();
    return changed;
}

bool color_row(const char* label, float col[4]) {
    if (!col) return false;

    ImGui::PushID(col);
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##color", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    const float h = anim(ImGui::GetID("##hover"), hovered, 20.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, kRowH, h, 0.f);
    row_text(dl, p, kRowH, 14.f, c_text2, shown(label));

    const ImVec2 s0(p.x + w - 13.f - 44.f, p.y + (kRowH - 18.f) * 0.5f);
    const ImVec2 s1(s0.x + 44.f, s0.y + 18.f);

    char hex[12]{};
    std::snprintf(hex, sizeof(hex), "#%02X%02X%02X",
                  static_cast<int>(std::clamp(col[0], 0.f, 1.f) * 255.f),
                  static_cast<int>(std::clamp(col[1], 0.f, 1.f) * 255.f),
                  static_cast<int>(std::clamp(col[2], 0.f, 1.f) * 255.f));

    ImGui::PushFont(font_micro);
    const ImVec2 hs = ImGui::CalcTextSize(hex);
    dl->AddText(ImVec2(s0.x - 10.f - hs.x, p.y + (kRowH - hs.y) * 0.5f),
                hovered ? c_dim : c_faint, hex);
    ImGui::PopFont();

    dl->AddRectFilled(s0, s1, ImGui::ColorConvertFloat4ToU32(
        ImVec4(col[0], col[1], col[2], 1.f)), 5.f);
    dl->AddRect(s0, s1, hovered ? with_alpha(c_text2, 0.9f) : with_alpha(c_stroke2, 0.9f),
                5.f, 0, 1.f);

    if (col[3] < 0.999f) {
        const float a = std::clamp(col[3], 0.f, 1.f);
        dl->AddRectFilled(ImVec2(s0.x, s1.y - 2.f), ImVec2(s1.x, s1.y),
                          with_alpha(IM_COL32(255, 255, 255, 255), 0.9f), 1.f);
        dl->AddRectFilled(ImVec2(s0.x, s1.y - 2.f),
                          ImVec2(s0.x + (s1.x - s0.x) * a, s1.y), c_accent, 1.f);
    }

    if (hovered) tooltip(explain_colour(label, nullptr));

    if (clicked) ImGui::OpenPopup("##picker");

    bool changed = false;

    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.f, 10.f));
    if (ImGui::BeginPopup("##picker")) {
        ImGui::SetNextItemWidth(236.f);
        changed = ImGui::ColorPicker4("##p", col,
                                      ImGuiColorEditFlags_AlphaBar |
                                      ImGuiColorEditFlags_AlphaPreviewHalf |
                                      ImGuiColorEditFlags_NoInputs);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar();

    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool input_text(const char* label, char* buf, std::size_t size, const char* tip) {
    if (!buf || size == 0) return false;

    ImGui::PushID(static_cast<const void*>(buf));
    ImGui::PushID(label);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;
    const float  h = kRowH + 8.f;

    // The label keeps its own width in donkey mode: the field must not jump left
    // when the text it sits beside turns into one character.
    const float label_w = std::min(ImGui::CalcTextSize(label).x + 18.f, w * 0.42f);

    ImGui::Dummy(ImVec2(w, h));

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, h, 0.f, 0.f);
    row_text(dl, p, h, 14.f, c_text2, shown(label));

    constexpr float field_h = 26.f;

    ImGui::SetCursorScreenPos(ImVec2(p.x + label_w, p.y + (h - field_h) * 0.5f));
    ImGui::SetNextItemWidth(std::max(w - label_w - 10.f, 40.f));

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(9.f, 4.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, 6.f);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(
        with_alpha(c_stroke, 0.9f)));

    const bool changed = ImGui::InputText("##in", buf, size);

    const bool focused = ImGui::IsItemActive();
    const ImVec2 rmin = ImGui::GetItemRectMin();
    const ImVec2 rmax = ImGui::GetItemRectMax();

    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);

    if (focused) {
        dl->AddRect(ImVec2(rmin.x - 1.f, rmin.y - 1.f),
                    ImVec2(rmax.x + 1.f, rmax.y + 1.f),
                    with_alpha(c_accent, 0.55f), 7.f, 0, 1.f);
    }

    if (ImGui::IsItemHovered()) tooltip(explain_field(label, tip));

    // The label is painted, not an item, so the left half of the row is a rect
    // test instead of an item query.
    if (g_donkey && ImGui::IsWindowHovered() &&
        ImGui::IsMouseHoveringRect(ImVec2(p.x, p.y), ImVec2(p.x + label_w, p.y + h))) {
        tooltip(explain_field(label, nullptr));
    }

    ImGui::PopID();
    ImGui::PopID();
    return changed;
}

bool key_row(const char* label, int* key) {
    if (!key) return false;

    ImGui::PushID(key);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##key", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();

    bool changed = false;

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        g_key_capture      = key;
        g_key_release_wait = true;
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        if (g_key_capture == key) g_key_capture = nullptr;
        if (*key != 0) { *key = 0; changed = true; }
    }

    if (g_key_capture == key) {
        if (g_key_release_wait) {
            if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) g_key_release_wait = false;
        } else if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            g_key_capture = nullptr;
        } else {
            for (int vk = 0x01; vk <= 0xFE; ++vk) {
                if (vk == VK_ESCAPE || vk == VK_RBUTTON) continue;
                if ((GetAsyncKeyState(vk) & 0x8000) == 0) continue;

                *key          = vk;
                changed       = true;
                g_key_capture = nullptr;
                break;
            }
        }
    }

    const float h = anim(ImGui::GetID("##hover"), hovered, 20.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, kRowH, h, g_key_capture == key ? 1.f : 0.f);
    row_text(dl, p, kRowH, 14.f, c_text2, shown(label));

    if (g_key_capture == key) {
        keycap(dl, p.x + w - 13.f, p.y + kRowH * 0.5f, "press a key", c_accent,
               with_alpha(c_accent, 0.5f), 84.f);
    } else {
        keycap(dl, p.x + w - 13.f, p.y + kRowH * 0.5f,
               *key ? binds::key_name(*key) : "unbound",
               *key ? c_text2 : c_faint,
               *key ? with_alpha(c_stroke2, 0.9f) : with_alpha(c_stroke, 0.7f));
    }

    if (hovered) tooltip(explain(label, nullptr));

    ImGui::PopID();
    return changed;
}

bool button(const char* label, const ImVec2& size, bool accent) {
    if (!label) return false;

    ImGui::PushID(label);

    const char* text = shown(label);

    const ImVec2 ts = ImGui::CalcTextSize(text);
    const ImVec2 sz(size.x > 0.f ? size.x : ts.x + 32.f,
                    size.y > 0.f ? size.y : 32.f);

    const ImVec2 p = ImGui::GetCursorScreenPos();

    ImGui::InvisibleButton("##btn", sz);
    const bool hovered = ImGui::IsItemHovered();
    const bool held    = ImGui::IsItemActive();
    const bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);

    const float h = anim(ImGui::GetID("##hover"), hovered, 22.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    const ImVec2 a = p;
    const ImVec2 b(p.x + sz.x, p.y + sz.y);
    constexpr float r = 7.f;

    if (accent) {
        const ImU32 base = lerp_col(IM_COL32(94, 124, 244, 255),
                                    IM_COL32(122, 154, 255, 255), h);

        dl->AddRectFilled(a, b, base, r);
        dl->AddRectFilledMultiColor(a, b,
                                    with_alpha(IM_COL32(255, 255, 255, 255), 0.12f),
                                    with_alpha(IM_COL32(255, 255, 255, 255), 0.06f),
                                    IM_COL32(0, 0, 0, 0), IM_COL32(0, 0, 0, 0));
        if (held) dl->AddRectFilled(a, b, IM_COL32(0, 0, 0, 26), r);
    } else {
        dl->AddRectFilled(a, b, lerp_col(c_card, c_card_hi, h), r);
        dl->AddRect(a, b, lerp_col(with_alpha(c_stroke, 0.75f),
                                   with_alpha(c_stroke2, 1.f), h), r, 0, 1.f);
    }

    const ImU32 fg = accent ? IM_COL32(11, 14, 24, 255)
                            : lerp_col(c_text2, c_text, h);

    dl->AddText(ImVec2(p.x + (sz.x - ts.x) * 0.5f,
                       p.y + (sz.y - ts.y) * 0.5f + (held && !accent ? 1.f : 0.f)), fg, text);

    if (hovered) tooltip(explain(label, nullptr));

    ImGui::PopID();
    return clicked;
}

bool bind_row(const char* label, const char* bind_id) {
    if (!bind_id) return false;

    ImGui::PushID(bind_id);

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::InvisibleButton("##bind", ImVec2(w, kRowH));
    const bool hovered = ImGui::IsItemHovered();

    bool changed = false;

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        binds::clear(bind_id);
        changed = true;
    } else if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        binds::toggle_capture(bind_id);
    }

    const bool cap = binds::capturing(bind_id);
    const int  k   = binds::key_of(bind_id);

    const float h = anim(ImGui::GetID("##hover"), hovered, 20.f);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, kRowH, h, cap ? 1.f : 0.f);
    row_text(dl, p, kRowH, 14.f, c_text2, shown(label));

    const char* text = cap ? "waiting" : (k ? binds::key_name(k) : "unbound");

    keycap(dl, p.x + w - 13.f, p.y + kRowH * 0.5f, text,
           cap ? c_accent : (k ? c_text2 : c_faint),
           cap ? with_alpha(c_accent, 0.5f)
               : (k ? with_alpha(c_stroke2, 0.9f) : with_alpha(c_stroke, 0.7f)),
           cap ? 62.f : 30.f);

    if (hovered) tooltip(explain(label, nullptr));

    ImGui::PopID();
    return changed;
}

bool search_box(char* buf, std::size_t size, float width, const char* hint) {
    if (!buf || size == 0) return false;

    ImGui::PushID("##search");

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = width > 0.f ? width : ImGui::GetContentRegionAvail().x;

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(30.f, 6.f));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, kRadius);
    ImGui::PushStyleVar(ImGuiStyleVar_FrameBorderSize, 1.f);
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ImGui::ColorConvertU32ToFloat4(c_card));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ImGui::ColorConvertU32ToFloat4(c_card_hi));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ImGui::ColorConvertU32ToFloat4(c_bg2));
    ImGui::PushStyleColor(ImGuiCol_Border, ImGui::ColorConvertU32ToFloat4(
        with_alpha(c_stroke, 0.9f)));
    ImGui::PushStyleColor(ImGuiCol_TextDisabled, ImGui::ColorConvertU32ToFloat4(c_faint));

    ImGui::SetNextItemWidth(w);
    const bool changed = ImGui::InputTextWithHint("##q", hint && *hint ? hint : "Search",
                                                 buf, size);

    const bool focused = ImGui::IsItemActive();
    const ImVec2 rmin = ImGui::GetItemRectMin();
    const ImVec2 rmax = ImGui::GetItemRectMax();

    ImGui::PopStyleColor(5);
    ImGui::PopStyleVar(3);

    ImDrawList* dl = ImGui::GetWindowDrawList();

    const float cy = (rmin.y + rmax.y) * 0.5f;

    dl->AddCircle(ImVec2(p.x + 15.f, cy), 4.2f,
                  focused ? c_accent : c_dim, 14, 1.4f);
    dl->AddLine(ImVec2(p.x + 18.2f, cy + 3.2f),
                ImVec2(p.x + 21.5f, cy + 6.5f),
                focused ? c_accent : c_dim, 1.6f);

    if (focused || buf[0] != '\0') {
        dl->AddRect(ImVec2(rmin.x - 1.f, rmin.y - 1.f),
                    ImVec2(rmax.x + 1.f, rmax.y + 1.f),
                    with_alpha(c_accent, focused ? 0.55f : 0.25f), kRadius + 1.f, 0, 1.f);
    }

    if (buf[0] != '\0') {
        const ImVec2 cb(rmax.x - 26.f, cy - 8.f);

        ImGui::SetCursorScreenPos(cb);
        ImGui::InvisibleButton("##clear", ImVec2(16.f, 16.f));

        const bool hovered = ImGui::IsItemHovered();

        dl->AddCircleFilled(ImVec2(cb.x + 8.f, cb.y + 8.f), 8.f,
                            hovered ? with_alpha(c_stroke2, 0.95f) : with_alpha(c_track, 0.9f),
                            16);
        const ImU32 xc = hovered ? c_text : c_dim;
        dl->AddLine(ImVec2(cb.x + 5.f, cb.y + 5.f), ImVec2(cb.x + 11.f, cb.y + 11.f), xc, 1.3f);
        dl->AddLine(ImVec2(cb.x + 11.f, cb.y + 5.f), ImVec2(cb.x + 5.f, cb.y + 11.f), xc, 1.3f);

        if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) {
            buf[0] = '\0';
        }
    }

    ImGui::PopID();
    return changed;
}

void cancel_capture() {
    g_key_capture      = nullptr;
    g_key_release_wait = false;
}

void status_row(const char* label, const char* value, ImU32 value_col) {
    if (!label || !value) return;

    const ImVec2 p = ImGui::GetCursorScreenPos();
    const float  w = ImGui::GetContentRegionAvail().x;

    ImGui::Dummy(ImVec2(w, kRowH));

    ImDrawList* dl = ImGui::GetWindowDrawList();

    row_surface(dl, p, w, kRowH, 0.f, 0.f);
    row_text(dl, p, kRowH, 14.f, c_text2, shown(label));
    right_text(dl, p, kRowH, p.x + w - 13.f, value_col, value);

    if (g_donkey && ImGui::IsItemHovered()) tooltip(explain(label, nullptr));
}

} // namespace ui
