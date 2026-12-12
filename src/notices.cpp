#include "notices.hpp"
#include <algorithm>
#include <iterator>

namespace smutard {
namespace {
struct Phrase {
    std::wstring_view original, translated;
    std::wstring_view alternate{}; // Some RD maps contain Russian text for the same pickup.
};

constexpr Phrase english[] = {{L"АПТЕЧКА ВОСТАНОВИЛА ЖИЗНЬ", L"The medkit restored health"},
                              {L"ВЗЯЛ АВТОМАТ", L"Picked up a machine gun"},
                              {L"ВЗЯЛ ЖЕЛТЫЙ КЛЮЧ", L"Picked up a yellow key"},
                              {L"ВЗЯЛ ЗЕЛЕНЫЙ КЛЮЧ", L"Picked up a green key"},
                              {L"ВЗЯЛ МАГАЗИН С ПАТРОНАМИ", L"Picked up a magazine"},
                              {L"ВЗЯЛ ПОРОХ И ПУЛИ", L"Picked up powder and bullets"},
                              {L"ВЗЯЛ ПОСОХ БОЯРИНА", L"Picked up the boyar's staff"},
                              {L"ВЗЯЛ ПОСОХИ БОЯРИНА", L"Picked up the boyar's staves"},
                              {L"ВЗЯЛ РУЖЬЕ", L"Picked up a gun"},
                              {L"ВЗЯЛ СЕКИРУ", L"Picked up a pole axe"},
                              {L"ВЗЯЛ СИНИЙ КЛЮЧ", L"Picked up a blue key"},
                              {L"ВЗЯЛ ТОПОРЫ", L"Picked up axes"},
                              {L"ЖИЗНЬ ПОЛНОСТЬЮ ВОСТАНОВЛЕНА", L"Health fully restored"},
                              {L"Курсор", L"Cursor"},
                              {L"МУХОМОРЫ ОТНЯЛИ ЖИЗНЬ", L"The mushrooms reduced health"},
                              {L"ОГОНЬ ОТНЯЛ ЖИЗНЬ", L"The fire reduced health"},
                              {L"ПОЙЛО ОТНЯЛО ЖИЗНЬ", L"The drink reduced health"},
                              {L"УНИЧТОЖИЛ БОЧКУ", L"Destroyed a barrel"},
                              {L"УНИЧТОЖИЛ ДЕРЕВО", L"Destroyed a tree"},
                              {L"УНИЧТОЖИЛ КУСТ", L"Destroyed a bush"}};
constexpr Phrase russian[] = {{L"Door opened", L"ДВЕРЬ ОТКРЫЛАСЬ"},
                              {L"Progress not saved", L"ПРОГРЕСС НЕ СОХРАНЕН"},
                              {L"Door closed", L"ДВЕРЬ ЗАКРЫЛАСЬ"},
                              {L"Need a yellow key", L"НУЖЕН ЖЕЛТЫЙ КЛЮЧ"},
                              {L"Need a blue key", L"НУЖЕН СИНИЙ КЛЮЧ"},
                              {L"Need a green key", L"НУЖЕН ЗЕЛЕНЫЙ КЛЮЧ"},
                              {L"Secret door", L"ДВЕРЬ ОТКРЫВАЕТСЯ В ДРУГОМ МЕСТЕ"},
                              {L"NEED KEY?", L"НУЖЕН КЛЮЧ ?"},
                              {L"Press Use to continue", L"Для продолжения нажмите \"Действие\""},
                              {L"apple has restored health", L"Яблоко восстановило здоровье", L"яблоко востановило жизнь"},
                              {L"drink has reduced health", L"Пойло отняло здоровье"},
                              {L"has destroyed a barrel", L"Бочка разбита"},
                              {L"milk has restored health", L"Молоко восстановило здоровье"},
                              {L"mushrooms have reduced health", L"Мухоморы отняли здоровье", L"мухоморы отняли жизнь"},
                              {L"picked up a blue key", L"Взят синий ключ"},
                              {L"picked up a green key", L"Взят зелёный ключ"},
                              {L"picked up a gun", L"Взято ружьё", L"взял ружье"},
                              {L"picked up a machine gun", L"Взят автомат", L"взял автомат"},
                              {L"picked up a magazine", L"Взят магазин с патронами"},
                              {L"picked up a pole axe", L"Взята секира", L"взял секиру"},
                              {L"picked up a staff", L"Взят посох", L"взял посох"},
                              {L"picked up a yellow key", L"Взят жёлтый ключ"},
                              {L"picked up an axe", L"Взят топор", L"взял топор"},
                              {L"picked up powder and bullets", L"Взяты порох и пули", L"порох и пули"}};

// Unicode mapping for the non-contiguous portion of Windows-1251.
constexpr wchar_t high[] = {
    0x0402, 0x0403, 0x201a, 0x0453, 0x201e, 0x2026, 0x2020, 0x2021, 0x20ac, 0x2030, 0x0409, 0x2039, 0x040a,
    0x040c, 0x040b, 0x040f, 0x0452, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0xfffd, 0x2122,
    0x0459, 0x203a, 0x045a, 0x045c, 0x045b, 0x045f, 0x00a0, 0x040e, 0x045e, 0x0408, 0x00a4, 0x0490, 0x00a6,
    0x00a7, 0x0401, 0x00a9, 0x0404, 0x00ab, 0x00ac, 0x00ad, 0x00ae, 0x0407, 0x00b0, 0x00b1, 0x0406, 0x0456,
    0x0491, 0x00b5, 0x00b6, 0x00b7, 0x0451, 0x2116, 0x0454, 0x00bb, 0x0458, 0x0405, 0x0455, 0x0457};
} // namespace
std::wstring noticeText(std::string_view bytes, bool ru) {
    std::wstring text;
    for (unsigned char ch : bytes) {
        if (ch == '$' || ch == 0)
            break;
        if (ch < 32 || ch == ' ') {
            if (!text.empty() && text.back() != L' ')
                text.push_back(L' ');
        } else {
            text.push_back(ch < 0x80   ? wchar_t(ch)
                           : ch < 0xc0 ? high[ch - 0x80]
                                       : wchar_t(0x410 + ch - 0xc0));
        }
    }
    if (!text.empty() && text.back() == L' ')
        text.pop_back();
    if (text.empty()) return {};
    for (const auto &phrase : russian)
        if (phrase.alternate == text)
            return std::wstring(ru ? phrase.translated : phrase.original);
    auto begin = ru ? std::begin(russian) : std::begin(english);
    auto end = ru ? std::end(russian) : std::end(english);
    auto key = std::find_if(begin, end, [&](const Phrase &p) { return text == p.original; });
    return key == end ? text : std::wstring(key->translated);
}
} // namespace smutard
