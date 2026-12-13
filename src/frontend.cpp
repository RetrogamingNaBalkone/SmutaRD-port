#include "lighting.hpp"
#include "automap.hpp"
#include "gameplay.hpp"
#include "frontend.hpp"
#include "notices.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace smutard {
namespace {

using Bytes = std::string_view;

unsigned sample(Bytes data, std::size_t offset) { return static_cast<unsigned char>(data[offset]); }

unsigned word(Bytes data, std::size_t offset) {
    return sample(data, offset) | (sample(data, offset + 1) << 8);
}

Texture image(Bytes data, bool rd, Bytes palette, bool transparent) {
    if (data.size() < 18 || (!rd && palette.size() < 768))
        throw std::runtime_error("Incomplete frontend sprite or palette");
    Texture out;
    out.width = static_cast<int>(word(data, 0));
    out.height = static_cast<int>(word(data, 2));
    const auto count = static_cast<std::size_t>(out.width) * out.height;
    const auto stride = rd ? 2u : 1u;
    if (!count || count > (data.size() - 18) / stride)
        throw std::runtime_error("Invalid frontend sprite dimensions");
    out.pixels.resize(count);
    for (std::size_t i = 0; i < count; ++i) {
        const unsigned p = rd ? word(data, 18 + stride * i) : sample(data, 18 + i);
        if (transparent && !p)
            continue;
        unsigned r, g, b;
        if (rd) {
            r = expand5(p >> 11);
            g = expand6((p >> 5) & 63);
            b = expand5(p & 31);
        } else {
            r = sample(palette, p * 3) * 4;
            g = sample(palette, p * 3 + 1) * 4;
            b = sample(palette, p * 3 + 2) * 4;
        }
        out.pixels[i] = 0xff000000u | r << 16 | g << 8 | b;
    }
    return out;
}

void blit(Texture &out, const Texture &in, int sx, int sy, int sw, int sh, int dx, int dy, int dw, int dh) {
    for (int y = std::max(0, dy); y < std::min(out.height, dy + dh); ++y) {
        const int iy = sy + (y - dy) * sh / dh;
        for (int x = std::max(0, dx); x < std::min(out.width, dx + dw); ++x) {
            const int ix = sx + (x - dx) * sw / dw;
            const auto c = in.pixels[iy * in.width + ix];
            if (c >> 24)
                out.pixels[y * out.width + x] = c;
        }
    }
}

// FONT8 is the VGA code page 866 font in both archives.
unsigned fontCode(wchar_t ch) {
    if (ch >= L'А' && ch <= L'п')
        return 0x80 + unsigned(ch - L'А');
    if (ch >= L'р' && ch <= L'я')
        return 0xe0 + unsigned(ch - L'р');
    if (ch == L'Ё')
        return 0xf0;
    if (ch == L'ё')
        return 0xf1;
    return unsigned(ch) <= 127 ? unsigned(ch) : unsigned('?');
}

void label(Texture &out, const std::string &font, int x, int y, int scale, std::wstring_view text,
           std::uint32_t color = 0xffff4834u, bool shadowed = true) {
    for (wchar_t ch : text) {
        const auto glyph = fontCode(ch);
        for (int shadow = shadowed ? 1 : 0; shadow >= 0; --shadow) {
            for (int row = 0; row < 8; ++row) {
                unsigned bits = static_cast<unsigned char>(font[8 * glyph + row]);
                for (int col = 0; col < 8; ++col) {
                    if (!(bits & (0x80 >> col)))
                        continue;
                    for (int py = 0; py < scale; ++py) {
                        int dy = y + row * scale + py + shadow;
                        if (dy < 0 || dy >= out.height)
                            continue;
                        for (int px = 0; px < scale; ++px) {
                            int dx = x + col * scale + px + shadow;
                            if (dx >= 0 && dx < out.width)
                                out.pixels[dy * out.width + dx] = shadow ? 0xff280000u : color;
                        }
                    }
                }
            }
        }
        x += 8 * scale;
    }
}

struct OptionLayout {
    int scale, x, y, width, rowHeight, capacity, first;
};

OptionLayout layout(int w, int h, int selected, int count) {
    int scale = std::max(1, w / 320);
    int left = 9 * scale, y = std::max(h / 4, 33 * scale) + 22 * scale;
    int rowHeight = 14 * scale;
    int capacity = std::max(1, (h - y - 9 * scale) / rowHeight);
    int first = std::clamp(selected - capacity / 2, 0, std::max(0, count - capacity));
    return {scale, left, y, w - 2 * left, rowHeight, capacity, first};
}

std::wstring displayText(std::string_view text, int limit) {
    std::wstring result;
    for (std::size_t i = 0; i < text.size();) {
        auto lead = static_cast<unsigned char>(text[i++]);
        unsigned code = lead, tail = 0;
        if (lead >= 0xc2 && lead < 0xe0) {
            code = lead & 31;
            tail = 1;
        } else if (lead >= 0xe0 && lead < 0xf0) {
            code = lead & 15;
            tail = 2;
        } else if (lead >= 0xf0 && lead < 0xf5) {
            code = lead & 7;
            tail = 3;
        } else if (lead >= 128)
            code = '?';
        for (unsigned j = 0; j < tail; ++j) {
            if (i == text.size() || (static_cast<unsigned char>(text[i]) & 0xc0) != 0x80) {
                code = '?';
                break;
            }
            code = (code << 6) | (static_cast<unsigned char>(text[i++]) & 63);
        }
        if (code == 0x2013 || code == 0x2014)
            code = '-';
        if (code == 0xa0 || code == 0x202f)
            code = ' ';
        if (code > 0xffff || (code >= 0xd800 && code <= 0xdfff))
            code = '?';
        result.push_back(static_cast<wchar_t>(code));
    }
    if (int(result.size()) > limit && limit >= 5) {
        const int right = (limit - 3) / 3;
        result = result.substr(0, limit - 3 - right) + L"..." + result.substr(result.size() - right);
    }
    return result;
}

struct Glyph {
    int x, y, w, h;
};
// Rd.EXE 0x405210, FONT1 digit records starting at 0x43fecc.
constexpr std::array<Glyph, 10> digits = {{{4, 55, 18, 26},
                                           {26, 55, 13, 26},
                                           {43, 55, 17, 26},
                                           {63, 55, 18, 27},
                                           {83, 55, 22, 26},
                                           {109, 55, 15, 27},
                                           {129, 55, 18, 27},
                                           {151, 55, 17, 29},
                                           {170, 55, 19, 26},
                                           {191, 55, 18, 27}}};

constexpr std::array<Glyph, 26> capital = {{
    {1, 96, 29, 29},    {31, 96, 26, 29},   {61, 96, 27, 29},   {90, 96, 28, 29},   {119, 96, 27, 39},
    {147, 96, 24, 29},  {174, 96, 29, 29},  {206, 96, 31, 39},  {238, 96, 15, 29},  {253, 96, 20, 33},
    {275, 96, 31, 29},  {308, 96, 25, 29},  {334, 96, 38, 29},  {1, 138, 28, 29},   {33, 138, 29, 29},
    {65, 138, 24, 29},  {91, 138, 29, 35},  {122, 138, 28, 29}, {153, 138, 19, 29}, {176, 138, 25, 29},
    {203, 138, 28, 29}, {234, 138, 28, 29}, {264, 138, 40, 29}, {305, 138, 27, 29}, {334, 138, 29, 29},
    {365, 138, 25, 29},
}};
constexpr std::array<Glyph, 26> lowercase = {{
    {2, 180, 19, 29},   {23, 180, 21, 29},  {46, 180, 17, 29},  {65, 180, 21, 29},  {88, 180, 17, 29},
    {106, 180, 14, 29}, {121, 180, 19, 38}, {141, 180, 21, 29}, {164, 180, 10, 29}, {174, 180, 12, 38},
    {190, 180, 21, 29}, {213, 180, 10, 29}, {224, 180, 34, 29}, {2, 222, 22, 29},   {25, 222, 19, 29},
    {46, 222, 21, 37},  {69, 222, 21, 38},  {92, 222, 17, 29},  {111, 222, 14, 29}, {127, 222, 13, 29},
    {141, 222, 21, 29}, {164, 222, 19, 29}, {185, 222, 29, 29}, {215, 222, 19, 29}, {236, 222, 19, 37},
    {257, 222, 17, 29},
}};

Glyph noticeGlyph(wchar_t ch) {
    if (ch >= L'a' && ch <= L'z')
        return lowercase[ch - L'a'];
    if (ch >= L'A' && ch <= L'Z')
        return capital[ch - L'A'];
    if (ch >= L'0' && ch <= L'9')
        return digits[ch - L'0'];
    if (ch == L'?')
        return {301, 51, 17, 30};
    if (ch == L' ')
        return {0, 0, 16, 0};
    return {};
}

} // namespace

std::shared_ptr<Frontend> makeFrontend(bool rd, Bytes levelPalette, const std::string &sightName,
                                       const std::function<Bytes(const std::string &)> &resource) {
    // DAT directory strings use Windows-1251.
    const std::string splash = "\xc7\xc0\xd1\xd2\xc0\xc2\xca\xc0_";
    const auto palette = rd ? Bytes{} : resource(splash + "\xcf\xc0\xcb");
    auto ui = std::make_shared<Frontend>();
    ui->raisingDead = rd;
    if (!sightName.empty()) ui->sight = image(resource(sightName), rd, levelPalette, true);
    ui->title = image(resource(splash + "\xd1\xcf\xd0"), rd, palette, false);
    ui->menuRows = image(resource("MENU_SP"), rd, palette, true);
    ui->cursor = image(resource("CURSOR_SP"), rd, palette, true);
    if (!rd)
        ui->difficultyRows = image(resource("UROVEN_SP"), false, palette, true);
    if (rd) {
        ui->hudFont = image(resource("FONT1"), rd, palette, true);
    }
    ui->hudBits = std::string(resource("FONT8"));
    if ((rd && (ui->hudFont.width < 390 || ui->hudFont.height < 260)) || ui->hudBits.size() < 256 * 8)
        throw std::runtime_error("Incomplete HUD font");
    return ui;
}

void Frontend::setLanguage(std::string code) {
    for (char &ch : code)
        if (ch >= 'A' && ch <= 'Z')
            ch += 'a' - 'A';
    if (code != "auto" && code != "ru" && code != "en")
        throw std::invalid_argument("Unknown language: " + code);
    translated = (code == "ru" && raisingDead) || (code == "en" && !raisingDead);
}

Texture Frontend::fpsLabel(unsigned fps, int scale) const {
    const std::wstring text = L"FPS " + (fps ? std::to_wstring(fps) : L"--");
    Texture out;
    out.width = (int(text.size()) * 8 + 4) * scale;
    out.height = 12 * scale;
    out.pixels.assign(out.width * out.height, 0xff101010u);
    label(out, hudBits, 2 * scale, 2 * scale, scale, text, 0xfff0f0f0u, false);
    return out;
}

Texture Frontend::menu(int selected, bool pause) const {
    Texture out = title;
    const int x = raisingDead ? 190 : 95;
    const int y = raisingDead ? 110 : 55;
    const int step = raisingDead ? 53 : 23;
    const std::array<int, 3> rows = pause ? std::array<int, 3>{1, 0, 5} : std::array<int, 3>{0, 1, 5};
    for (int i = 0; i < 3; ++i) {
        if (translated) {
            const std::array<std::wstring_view, 3> labels =
                raisingDead
                    ? (pause ? std::array<std::wstring_view, 3>{L"Продолжить", L"Начать заново", L"Выход"}
                             : std::array<std::wstring_view, 3>{L"Новая игра", L"Продолжить", L"Выход"})
                    : (pause ? std::array<std::wstring_view, 3>{L"Resume", L"Restart", L"Exit"}
                             : std::array<std::wstring_view, 3>{L"New game", L"Continue", L"Exit"});
            label(out, hudBits, x, y + i * step, raisingDead ? 3 : 2, labels[i]);
            continue;
        }
        const int start = rows[i] * step;
        const int height = std::min(menuRows.height - start, rows[i] == 5 ? step + 2 : step);
        if (height <= 0)
            continue;
        blit(out, menuRows, 0, start, menuRows.width, height, x, y + i * step, menuRows.width, height);
    }
    const int cursorWidth = raisingDead ? 51 : cursor.width;
    const int cursorHeight = raisingDead ? 51 : cursor.height;
    blit(out, cursor, 0, 0, cursor.width, cursor.height, raisingDead ? 140 : 70,
         (raisingDead ? 100 : 50) + std::clamp(selected, 0, 2) * step, cursorWidth, cursorHeight);
    return out;
}

static constexpr std::array<std::wstring_view, 3> difficultyLabels{L"Hard", L"Normal", L"Easy"};

Texture Frontend::difficulty(int choice) const {
    Texture out = title;
    if (raisingDead)
        return out;
    const int top = 50 + 23 * std::clamp(choice, 0, 2);
    for (int y = top; y < top + 23; ++y)
        for (int x = 70; x < std::min(out.width, 95 + difficultyRows.width); ++x) {
            auto &pixel = out.pixels[y * out.width + x];
            pixel = 0xff000000u | (((pixel & 0xfefefeu) >> 1) + 0x482419u);
        }
    if (translated) {
        for (int i = 0; i < 3; ++i)
            label(out, hudBits, 95, 55 + i * 23, 2, difficultyLabels[i]);
    } else
        blit(out, difficultyRows, 0, 0, difficultyRows.width, difficultyRows.height, 95, 55,
             difficultyRows.width, difficultyRows.height);
    blit(out, cursor, 0, 0, cursor.width, cursor.height, 70, 50 + 23 * std::clamp(choice, 0, 2), cursor.width,
         cursor.height);
    return out;
}

Frontend::OptionHit Frontend::optionAt(int logicalX, int logicalY, int selected, int count) const {
    const auto b = layout(title.width, title.height, selected, count);
    if (logicalX < b.x || logicalX >= b.x + b.width)
        return {};
    if (logicalX >= b.x + b.width - 14 * b.scale) {
        const int end = b.y + b.capacity * b.rowHeight;
        if (b.first > 0 && logicalY >= b.y - 20 * b.scale && logicalY < b.y)
            return {std::max(0, selected - b.capacity), false};
        if (b.first + b.capacity < count && logicalY >= end - b.rowHeight && logicalY < end + 3 * b.scale)
            return {std::min(count - 1, selected + b.capacity), false};
    }
    if (logicalY < b.y)
        return {};
    const int row = (logicalY - b.y) / b.rowHeight;
    if (row >= b.capacity || b.first + row >= count)
        return {};
    return {b.first + row, true};
}

namespace {
struct MenuGlyph {
    int advance, left, top, width, height;
    const char *coverage;
};
#include "../third_party/menu/glyphs.inc"

const MenuGlyph &menuGlyph(bool rd, wchar_t ch) {
    int index = ch >= 32 && ch <= 126 ? ch - 32 :
                ch >= L'А' && ch <= L'я' ? 95 + ch - L'А' :
                ch == L'Ё' ? 159 : ch == L'ё' ? 160 : ch == L'°' ? 161 : '?' - 32;
    return rd ? rdGlyphs[index] : smutaGlyphs[index];
}

int menuWidth(bool rd, std::wstring_view text) {
    int width = 0;
    for (auto ch : text) width += menuGlyph(rd, ch).advance;
    return width;
}

// Composite the bitmap coverage directly into the cached, opaque menu.
void menuText(Texture &out, bool rd, int x, int baseline, int limit, std::wstring_view text,
              unsigned ink, int percent = 100) {
    const int width = menuWidth(rd, text);
    if (!width || limit <= 0) return;
    const int span = std::min(limit, width * percent / 100);
    auto scaleX = [&](int v) { return (v * span + width / 2) / width; };
    for (int shadow = 1; shadow >= 0; --shadow) {
        int pen = 0;
        for (auto ch : text) {
            const auto &g = menuGlyph(rd, ch);
            const int left = scaleX(pen + g.left);
            const int w = scaleX(pen + g.left + g.width) - left;
            pen += g.advance;
            const int h = (g.height * percent + 50) / 100;
            for (int j = 0; j < h; ++j) {
                const int y = baseline + g.top * percent / 100 + j + shadow * 2;
                if (y < 0 || y >= out.height) continue;
                for (int i = 0; i < w; ++i) {
                    const int px = x + left + i + shadow;
                    if (px < 0 || px >= out.width) continue;
                    const char c = g.coverage[(j * g.height / h) * g.width + i * g.width / w];
                    if (c == '0') continue;
                    const unsigned alpha = (c <= '9' ? c-'0' : c-'a'+10) * 17;
                    const unsigned color = shadow ? 0x210504 : ink;
                    auto &dst = out.pixels[y * out.width + px];
                    auto blend = [&](unsigned mask) {
                        return ((((color & mask) * alpha + (dst & mask) * (256-alpha)) >> 8) & mask);
                    };
                    dst = 0xff000000u | blend(0xff00ff) | blend(0x00ff00);
                }
            }
        }
    }
}
} // namespace

Texture Frontend::options(const std::string &heading, const std::vector<std::string> &rows,
                          int selected, int scrollAnchor, std::string_view hint) const {
    // Double Smuta's 320x200 background for lettering. Hit tests stay in title coordinates.
    Texture out;
    out.width = 640;
    out.height = raisingDead ? 480 : 400;
    out.pixels.resize(out.width * out.height);
    blit(out, title, 0, 0, title.width, title.height, 0, 0, out.width, out.height);
    const bool rd = raisingDead;
    const int count = int(rows.size());
    const auto b = layout(out.width, out.height, scrollAnchor < 0 ? selected : scrollAnchor, count);
    const int top = b.y - 40, end = b.y + b.rowHeight * std::min(b.capacity, count);
    const int bottom = std::min(out.height, end + (hint.empty() ? 6 : 68));
    const unsigned gold = rd ? 0xffc49a : 0xffd379;
    const unsigned ink = rd ? 0xffe6da : 0xf6dfb1;
    const unsigned edge = rd ? 0xc53522 : 0xa97736;
    for (int y = top; y < bottom; ++y)
        for (int x = b.x; x < b.x + b.width; ++x) {
            auto &p = out.pixels[y * out.width + x];
            const bool focus = y >= b.y && y < end && b.first + (y - b.y) / b.rowHeight == selected;
            const bool line = y == top || y == bottom-1 || y == b.y-2 || (!hint.empty() && y == end+3);
            const unsigned tint = focus ? (rd ? 0x8c180e : 0x722012) : (rd ? 0x100b0b : 0x120b06);
            p = 0xff000000u | (line ? edge : ((p & 0xf8f8f8u) >> 3) + tint);
        }
    menuText(out,rd,b.x+14,top+28,b.width-44,displayText(heading,80),gold,117);
    for (int i = 0; i < b.capacity && b.first+i < count; ++i) {
        const int row = b.first+i, y = b.y+i*b.rowHeight;
        if (row == selected)
            blit(out,cursor,0,0,cursor.width,cursor.height,b.x+3,y+2,22,24);
        auto text = displayText(rows[row],100);
        const auto split = text.find(L"  ");
        const int left = b.x+31, right = b.x+b.width-26;
        int available = right-left;
        if (split != std::wstring::npos) {
            const auto value = text.substr(split+2);
            const int w = std::min(menuWidth(rd,value),available*2/5);
            menuText(out,rd,right-w,y+21,w,value,gold);
            available -= w+15;
            text.resize(split);
        }
        menuText(out,rd,left,y+21,available,text,row == selected ? 0xffffff : ink);
    }
    if (b.first > 0) menuText(out,rd,b.x+b.width-22,top+29,20,L"^",gold);
    if (b.first+b.capacity < count) menuText(out,rd,b.x+b.width-22,end-5,20,L"v",gold);
    for (int line = 0; !hint.empty() && line < 2; ++line) {
        const auto split = hint.find('\n');
        menuText(out,rd,b.x+14,end+28+line*25,b.width-28,displayText(hint.substr(0,split),100),gold,90);
        if (split == std::string_view::npos) break;
        hint.remove_prefix(split+1);
    }
    return out;
}

static std::wstring attemptText(bool ru, int number) {
    return ru ? std::to_wstring(number) + L"  П О П Ы Т К А" : L"Attempt " + std::to_wstring(number);
}

void Frontend::drawAttempt(Texture &hud, int number) const {
    const bool ru = raisingDead ? translated : !translated;
    const auto text = attemptText(ru, number);
    if (raisingDead && !ru) {
        int width = 0;
        for (auto ch : text) width += noticeGlyph(ch).w + 1;
        int x = (hud.width - width) / 2;
        for (auto ch : text) {
            const auto g = noticeGlyph(ch);
            if (g.h) blit(hud, hudFont, g.x, g.y, g.w, g.h, x, hud.height/2 - 20, g.w, g.h);
            x += g.w + 1;
        }
    } else {
        const int scale = raisingDead ? 2 : 1;
        label(hud, hudBits, (hud.width - int(text.size()) * 8 * scale)/2, hud.height/2 - 4*scale,
              scale, text, raisingDead ? 0xfffc4834u : 0xfff4f4f4u, false);
    }
}

static std::vector<std::wstring> resultLines(bool raisingDead, bool ru, bool final, int minutes,
                                             int kills, int total) {
    std::vector<std::wstring> lines;
    if (!final) {
        lines = {(ru ? L"Время игры: " : L"Time ") + std::to_wstring(minutes) + (ru ? L" мин" : L" min"),
                 (ru ? L"Убито монстров " : L"Kills ") + std::to_wstring(kills) + L"/" + std::to_wstring(total)};
    } else if (raisingDead) {
        lines = ru ? std::vector<std::wstring>{L"Игра окончена.", L"Поздравляем!", L"Вы спасли мир."}
                   : std::vector<std::wstring>{L"Game over.", L"congratulation!", L"You have rescued the world."};
    } else {
        lines = ru ? std::vector<std::wstring>{L"Вот и все! Вы спасли свое тело и душу",
                         L"от ужасов подземелий, но смогли ли вы", L"остановить,надвигающююся на мир Смуту?"}
                   : std::vector<std::wstring>{L"You have saved your body and soul",
                         L"from the horrors of the dungeons.", L"But did you stop the Time of Troubles",
                         L"from descending on the world?"};
    }
    return lines;
}

void Frontend::drawResult(Texture &hud, bool final, int minutes, int kills, int total) const {
    const bool ru = raisingDead ? translated : !translated;
    const auto lines = resultLines(raisingDead, ru, final, minutes, kills, total);
    const int scale = raisingDead ? 2 : 1;
    const int spacing = 12 * scale;
    int y = (hud.height - int(lines.size()) * spacing) / 2;
    std::size_t longest = 0;
    for (const auto &line : lines) longest = std::max(longest, line.size());
    const int left = std::max(0, (hud.width - int(longest) * 8 * scale) / 2 - 4 * scale);
    for (int row = std::max(0, y - 4 * scale); row < std::min(hud.height, y + int(lines.size()) * spacing); ++row)
        std::fill_n(hud.pixels.begin() + row * hud.width + left, hud.width - 2 * left, 0xff241b15u);
    for (const auto &line : lines) {
        label(hud, hudBits, (hud.width - int(line.size()) * 8 * scale) / 2, y, scale, line, 0xffffe8b3u);
        y += spacing;
    }
}

Texture Frontend::scaledSight(int width, int height, float scale) const {
    if (sight.pixels.empty() || width < 2 || height < 2) return {};
    // The originals truncate the scaled dimensions before applying the view fraction.
    const float sy = height == 240 ? 1.f : height == 480 ? 2.f : height / 200.f;
    const int w = std::clamp(int(int(sight.width * (width / 320.f)) * scale), 2, width);
    const int h = std::clamp(int(int(sight.height * sy) * scale), 2, height);
    Texture out{w,h,{}};
    out.pixels.resize(std::size_t(w)*h);
    // The sprite polygon spans inclusive endpoints. Interpolate the source in Q16.
    const auto dx = (std::int64_t(sight.width-1) << 16) / (w-1);
    const auto dy = (std::int64_t(sight.height-1) << 16) / (h-1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            out.pixels[y*w+x] = sight.pixels[(y*dy >> 16)*sight.width + (x*dx >> 16)];
    return out;
}

Texture Frontend::hud(int health, int ammo, int width, int height, std::string_view notice) const {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384)
        throw std::runtime_error("Invalid HUD dimensions");
    Texture out{width, height, std::vector<std::uint32_t>(static_cast<std::size_t>(width) * height)};
    if (!raisingDead) {
        // SMUTA 0x408534 draws each complete FONT8 strip through the
        // inclusive textured rectangle at 0x4020bc, including its padding.
        const float sx = width / 320.f;
        const float sy = height == 240 ? 1.f : height == 480 ? 2.f : height / 200.f;
        auto strip = [&](std::wstring_view text, int columns, int x, int top, int inset) {
            Texture source{columns * 8, 10, {}};
            source.pixels.resize(source.width * source.height);
            label(source, hudBits, inset, 0, 1, text, 0xfff4f4f4u, false);
            const int left = int(x * sx);
            const int w = int(source.width * sx), h = int(source.height * sy);
            if (w < 2 || h < 2) return;
            const auto dx = (std::int64_t(source.width - 1) << 16) / (w - 1);
            const auto dy = (std::int64_t(source.height - 1) << 16) / (h - 1);
            for (int j = 0; j < h && top + j < height; ++j)
                for (int i = 0; i < w && left + i < width; ++i) {
                    const auto pixel = source.pixels[(j * dy >> 16) * source.width + (i * dx >> 16)];
                    if (pixel) out.pixels[(top + j) * width + left + i] = pixel;
                }
        };
        const int base = int(height - 200 * double(sy));
        const int top = int(base + 188 * double(sy));
        strip(std::to_wstring(std::max(0, health)), 4, 10, top, 0);
        if (ammo >= 0) strip(std::to_wstring(ammo), 4, 290, top, 0);
        if (!notice.empty()) {
            auto text = noticeText(notice, !translated);
            if (text.size() > 38) text.resize(38);
            strip(text, int(text.size()) + 2, 10, int(10 * sy), 8);
        }
        return out;
    }
    const int baseW = 640, baseH = 480;
    auto number = [&](int value, int x, int y) {
        for (const char digit : std::to_string(std::max(value, 0))) {
            const auto g = digits[digit - '0'];
            const int left = x * width / baseW, top = y * height / baseH;
            blit(out, hudFont, g.x, g.y, g.w, g.h, left, top, (x + g.w) * width / baseW - left,
                 (y + g.h) * height / baseH - top);
            x += g.w + 1;
        }
    };
    if (!notice.empty()) {
        const auto text = noticeText(notice, translated);
        const bool atlas = std::all_of(text.begin(), text.end(), [](wchar_t ch) { return noticeGlyph(ch).w > 0; });
        Texture line{baseW, 42, {}};
        line.pixels.resize(line.width * line.height);
        int x = 0;
        for (auto ch : text) {
            if (atlas) {
                const auto g = noticeGlyph(ch);
                blit(line, hudFont, g.x, g.y, g.w, g.h, x, 0, g.w, g.h);
                x += g.w + 1;
            } else {
                const int scale = 2;
                const auto glyph = fontCode(ch);
                for (int row = 0; row < 8; ++row) {
                    const unsigned bits = static_cast<unsigned char>(hudBits[8 * glyph + row]);
                    for (int col = 0; col < 8; ++col)
                        if (bits & (0x80 >> col)) {
                            for (int py = 0; py < scale; ++py)
                                for (int px = 0; px < scale; ++px) {
                                    int dx = x + col * scale + px;
                                    if (dx < line.width)
                                        line.pixels[(row * scale + py) * line.width + dx] =
                                            0xfffc4834u;
                                }
                        }
                }
                x += 8 * scale;
            }
            if (x >= baseW)
                break;
        }
        int left = 27 * width / baseW, top = 9 * height / baseH;
        blit(out, line, 0, 0, line.width, line.height, left, top, width, line.height * height / baseH);
    }
    number(health, 40, 440);
    if (ammo >= 0) number(ammo, 520, 440);
    return out;
}

bool Automap::needsRedraw(const World &world, const Gameplay &game) {
    // The map stays live while the simulation runs. A door can become passable
    // several frames after it stops blocking sight.
    for (const auto &door : world.doors.panels) {
        const bool now = world.doors.states[door.symbol].passable();
        if (now != passable[door.symbol]) {
            passable[door.symbol] = now;
            changed = true;
        }
    }
    const int time = game.elapsedMinutes();
    if (!changed && minutes == time && kills == game.kills && keys == game.keys &&
        poleaxeCharge == game.rules.poleaxeCharge && ammo == game.ammo && capacity == game.capacity && owned == game.owned)
        return false;
    changed = false;
    minutes = time;
    kills = game.kills;
    keys = game.keys;
    poleaxeCharge = game.rules.poleaxeCharge;
    ammo = game.ammo;
    capacity = game.capacity;
    owned = game.owned;
    return true;
}

Texture Automap::draw(const World &world, const Gameplay &game, const View &view, int level) const {
    const auto &ui = *world.frontend;
    const bool rd = ui.raisingDead, ru = rd == ui.translated;
    Texture out;
    out.width = 640;
    out.height = 480;
    out.pixels.assign(640*480, 0xff161616u);
    auto rect = [&](int x, int y, int w, int h, std::uint32_t color) {
        const int left = std::clamp(x,0,640), right = std::clamp(x+w,0,640);
        for (int j = std::max(y,0); j < std::min(y+h,480); ++j)
            std::fill(out.pixels.begin()+640*j+left, out.pixels.begin()+640*j+right, color);
    };
    const auto accent = rd ? 0xffd26c51u : 0xffcbc078u;
    const auto ink = 0xfff4ead7u, muted = 0xff938c83u;
    const auto background = rd ? 0xff22262bu : 0xff443529u;
    const auto keyColor = [](int mask) {
        return mask == 1 ? 0xffffd551u : mask == 2 ? 0xff75b7ffu : mask == 4 ? 0xff7ed577u : 0xffff994du;
    };
    const auto title = (ru ? L"Уровень " : L"Level ") + std::to_wstring(level);
    label(out,ui.hudBits,12,14,2,title,ink,false);
    const auto hp = (ru ? L"Здоровье " : L"Health ") + std::to_wstring(game.health);
    label(out,ui.hudBits,630-16*int(hp.size()),14,2,hp,ink,false);
    rect(12,452,16,6,keyColor(0));
    label(out,ui.hudBits,38,448,2,ru ? L"Дверь" : L"Door",muted,false);
    rect(170,450,12,12,0xff64efe4u);
    label(out,ui.hudBits,192,448,2,ru ? L"Выход" : L"Exit",muted,false);
    label(out,ui.hudBits,414,448,2,ru ? L"Esc  Назад" : L"Esc  Back",muted,false);
    const int step = std::max(1, 384 / std::max(world.width,world.height));
    const int left = 12, top = 46;
    rect(left-4,top-4,world.width*step+10,world.height*step+10,accent);
    rect(left-2,top-2,world.width*step+6,world.height*step+6,background);
    auto known = [&](int x, int y) {
        return x >= 0 && y >= 0 && x < world.width && y < world.height &&
               !explored.empty() && explored[y*world.width+x];
    };
    auto mapX = [&](int x) { return left + (world.width-1-x)*step; };
    auto mapY = [&](int y) { return top + y*step; };
    // SMUTA 0x4158d8 visits the world in ascending X but draws from right to left.
    for (int y=0; y<world.height; ++y) for (int x=0; x<world.width; ++x) {
        if (!known(x,y)) continue;
        const auto &c = world.cells[y*world.width+x];
        if (c.mapType == 2) continue;
        const auto floor = rd ? (c.terrainType == 12 ? 0xff456d81u : 0xff626566u)
                              : world.mapPalette[c.floorColor];
        rect(mapX(x),mapY(y),step,step,floor);
    }
    for (int y=0; y<world.height; ++y) for (int x=0; x<world.width; ++x) {
        if (!known(x,y)) continue;
        const auto &c = world.cells[y*world.width+x];
        const int u = mapX(x), v = mapY(y);
        if (c.mapType == 2) {
            const auto color = rd ? 0xffded8c4u : world.mapPalette[c.mapColor];
            auto empty = [&](int a, int b) {
                return known(a,b) && world.cells[b*world.width+a].mapType != 2;
            };
            if (empty(x-1,y)) rect(u+step,v,2,step+2,color);
            if (empty(x+1,y)) rect(u,v,2,step+2,color);
            if (empty(x,y-1)) rect(u,v,step+2,2,color);
            if (empty(x,y+1)) rect(u,v+step,step+2,2,color);
        } else if (world.objects->exits[y*world.width+x]) {
            rect(u,v,step,step,0xff64efe4u);
        }
    }
    for (const auto &door : world.doors.panels) {
        if (!known(door.x,door.y) || world.doors.replaced(door.y*world.width+door.x)) continue;
        const int x = mapX(door.x), y = mapY(door.y);
        const auto &c = world.cells[door.y*world.width+door.x];
        const auto color = door.type == 7 ? keyColor(door.mask) :
                           rd ? 0xffded8c4u : world.mapPalette[c.mapColor];
        const bool pass = door.type == 7 && world.doors.states[door.symbol].passable();
        if (door.horizontal || !door.vertical) {
            rect(x,y+step/2,pass ? 2 : step+2,2,color);
            if (pass) rect(x+step,y+step/2,2,2,color);
        } else {
            rect(x+step/2,y,2,pass ? 2 : step+2,color);
            if (pass) rect(x+step/2,y+step,2,2,color);
        }
    }
    const int px = mapX(int(view.x))+step/2, py = mapY(int(view.y))+step/2;
    const float dx = -std::cos(view.yaw), dy = std::sin(view.yaw);
    for (int y=-9; y<=9; ++y) for (int x=-9; x<=9; ++x) {
        const float along = x*dx+y*dy, across = std::abs(x*dy-y*dx);
        if (along >= -5 && along <= 9 && across <= (9-along)*.47f)
            rect(px+x,py+y,1,1,along >= -3 && across <= (6-along)*.47f ? 0xffffeb62u : 0xff21160bu);
    }

    auto text = [&](int y, const std::wstring &s, unsigned color) {
        label(out,ui.hudBits,414,y,2,s,color,false);
    };
    auto ratio = [](int a, int b) { return std::to_wstring(a)+L"/"+std::to_wstring(b); };
    text(44,ru ? L"Время игры" : L"Time",accent);
    text(66,std::to_wstring(game.elapsedMinutes())+(ru ? L" мин" : L" min"),ink);
    text(96,ru ? L"Убито врагов" : L"Enemies slain",accent);
    text(118,ratio(game.kills,world.objects->totalEnemies),ink);
    text(154,ru ? L"Оружие" : L"Weapons",accent);
    const wchar_t *names[] = {L"", L"Секира", L"Ружьё", L"Топоры", L"Автомат", L"Посох"};
    const wchar_t *english[] = {L"", L"Poleaxe", L"Gun", L"Axes", L"Rifle", L"Staff"};
    for (int i=1; i<=5; ++i) {
        const int y = 180+24*(i-1);
        const auto color = game.owned[i] ? ink : muted;
        text(y,ru ? names[i] : english[i],color);
        if (game.rules.freePoleaxe(i) && game.owned[i]) continue;
        const auto count = game.owned[i] ? ratio(game.ammo[i],game.capacity[i]) : L"-";
        label(out,ui.hudBits,632-16*int(count.size()),y,2,count,color,false);
    }
    text(316,ru ? L"Ключи" : L"Keys",accent);
    const wchar_t *keys[] = {L"Жёлтый",L"Синий",L"Зелёный"};
    const wchar_t *keyNames[] = {L"Yellow",L"Blue",L"Green"};
    for (int i=0; i<3; ++i) {
        const int y = 344+i*26;
        const bool owned = game.keys & (1<<i);
        rect(414,y,16,16,owned ? keyColor(1<<i) : muted);
        if (!owned) rect(416,y+2,12,12,0xff161616u);
        label(out,ui.hudBits,442,y,2,ru ? keys[i] : keyNames[i],owned ? ink : muted,false);
    }
    return out;
}

} // namespace smutard
