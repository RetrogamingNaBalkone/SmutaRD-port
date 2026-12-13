// Compile the frontend here so the audit uses the exact glyph metrics and UTF-8 decoder.
#include "../../src/frontend.cpp"
#include "../../src/preferences.hpp"
#include "../../src/render.hpp"
#include <fstream>
#include <iostream>
#include <map>
#include <set>

using namespace smutard;
using P = Page;
namespace {
std::ofstream catalog;
std::filesystem::path output;
std::string utf8(const std::wstring &text) {
    const char *encoding=sizeof(wchar_t)==2 ? "UTF-16LE" : "UTF-32LE";
#if SDL_BYTEORDER == SDL_BIG_ENDIAN
    encoding=sizeof(wchar_t)==2 ? "UTF-16BE" : "UTF-32BE";
#endif
    char *result=SDL_iconv_string("UTF-8",encoding,reinterpret_cast<const char *>(text.c_str()),
                                  (text.size()+1)*sizeof(wchar_t));
    if (!result) throw std::runtime_error("Cannot encode catalog");
    std::string value(result);
    SDL_free(result);
    return value;
}
int failures = 0;
void check(bool pass, const std::string &key) {
    if (!pass && ++failures <= 12) std::cerr << key << '\n';
}
void emit(const std::string &id, const std::wstring &ru, const std::wstring &en) {
    check(!ru.empty() && !en.empty(), id + " empty");
    catalog << id << '\t' << utf8(ru) << '\t' << utf8(en) << '\n';
}
void glyphs(const Frontend &ui, const std::wstring &text, const std::string &id) {
    for (auto c : text) {
        if (c == L' ') continue;
        auto glyph = fontCode(c);
        auto start = ui.hudBits.begin() + 8 * glyph;
        check((glyph != '?' || c == '?') && std::any_of(start, start+8, [](char v){ return v != 0; }),
              id + " missing FONT8 glyph " + std::to_string(int(c)));
    }
}
void imageFile(Texture picture, const std::string &id) {
    auto *surface = SDL_CreateRGBSurfaceWithFormatFrom(picture.pixels.data(),picture.width,picture.height,
                                                        32,picture.width*4,SDL_PIXELFORMAT_ARGB8888);
    if (!surface) throw std::runtime_error(SDL_GetError());
    const int result = saveCapture(surface,(output/(id+".png")).u8string());
    SDL_FreeSurface(surface);
    if (result) throw std::runtime_error(SDL_GetError());
}
void menu(Frontend &ui, const std::string &game) {
    for (const auto &entry : std::map<P,std::string>{
        {P::Menu,"main"},{P::Pause,"pause"},{P::Settings,"settings"},
        {P::Graphics,"graphics"},{P::Sound,"sound"},{P::Controls,"controls"},
        {P::Keys,"keys"},{P::Gameplay,"gameplay"}}) {
        const auto page=entry.first;
        const auto prefix=game+".menu."+entry.second;
        auto title=[&](bool ru) { return displayText(menuTitle(page,ru),1000); };
        emit(prefix+".title",title(true),title(false));
        for (bool alt : {false,true}) {
            Preferences prefs;
            if (alt) {
                prefs.music=prefs.mouse=false;
                prefs.alwaysRun=true;
                prefs.renderer="opengl";
                prefs.resolution=5;
            }
            auto rows=[&](bool ru) {
                auto values=menuRows(page,ru,prefs,{},alt,false,0,ui.raisingDead,alt);
                if (page==P::Keys && alt) {
                    for (int i=0;i<int(actions.size());++i)
                        values[i]=menuRows(page,ru,prefs,{},true,true,i,true,true).at(i);
                }
                glyphs(ui,title(ru),prefix);
                check(title(ru).size()<=34,prefix+" long heading");
                for (auto &row:values) {
                    auto text=displayText(row,1000);
                    glyphs(ui,text,prefix);
                    check(text.size()<=46,prefix+" long row "+row);
                }
                if (!alt)
                    imageFile(ui.options(menuTitle(page,ru),values,0,-1,menuHint(page,0,ru,prefs.rules[ui.raisingDead])),prefix+(ru?".ru":".en"));
                if (page == P::Gameplay && !alt) {
                    for (int i=0; i<3; ++i) {
                        prefs.rules[ui.raisingDead].verticalAim=VerticalAim(i);
                        const auto list=menuRows(page,ru,prefs,{},false,false,2,ui.raisingDead,true);
                        imageFile(ui.options(menuTitle(page,ru),list,2,-1,menuHint(page,2,ru,prefs.rules[ui.raisingDead])),
                                  prefix+std::to_string(i)+(ru?".ru":".en"));
                    }
                }
                return values;
            };
            auto r=rows(true), e=rows(false);
            if (r.size()!=e.size()) throw std::runtime_error(prefix);
            for (size_t i=0;i<r.size();++i) {
                auto token=page==P::Keys && i<actions.size()?std::string(actions[i].name):std::to_string(i);
                emit(prefix+"."+token+(alt?".alt":".default"),displayText(r[i],1000),displayText(e[i],1000));
            }
        }
    }
}
void audit(Frontend &ui, const std::string &game) {
    std::set<std::string> seen;
    std::map<bool,Texture> strips;
    auto notice=[&](const std::string &key, const std::string &raw) {
        emit(key,noticeText(raw,true),noticeText(raw,false));
        if (!seen.insert(raw).second) return;
        for (bool ru:{false,true}) {
            ui.setLanguage(ru?"ru":"en");
            auto text=noticeText(raw,ru);
            if (ui.raisingDead && !ru) {
                int width=0;
                for (auto c:text) {
                    const auto g=noticeGlyph(c);
                    check(g.w>0,key+" missing atlas glyph");
                    width+=g.w+1;
                }
                check(width<=613,key+" cropped FONT1");
            } else {
                glyphs(ui,text,key);
                check(text.size()<=38,key+" cropped notice");
            }
            const int w=ui.raisingDead?640:320, h=w*3/4;
            auto hud=ui.hud(100,50,w,h,raw);
            check(std::any_of(hud.pixels.begin(),hud.pixels.begin()+w*h/4,[](auto p){return p!=0;}),
                  key+" blank notice");
            auto &sheet=strips[ru];
            sheet.width=w;
            const int rows=ui.raisingDead?52:22;
            sheet.height+=rows;
            sheet.pixels.insert(sheet.pixels.end(),hud.pixels.begin(),hud.pixels.begin()+w*rows);
        }
    };
    std::ifstream input(output/"source.tsv",std::ios::binary);
    for (std::string row;std::getline(input,row);) {
        auto sep=row.find('\t');
        if (row.find(game+".")==0) notice(row.substr(0,sep),row.substr(sep+1));
    }
    for (auto [key,text]:std::map<std::string,std::string>{
        {"yellow","Need a yellow key"},{"blue","Need a blue key"},{"green","Need a green key"},
        {"secret","Secret door"},{"unknown","NEED KEY?"},{"open","Door opened"},
        {"close","Door closed"},{"continue","Press Use to continue"}})
        notice(game+".event."+key,text);
    for (auto &entry:strips)
        imageFile(std::move(entry.second),game+(entry.first?".ru.notices":".en.notices"));
    menu(ui,game);
    if (!ui.raisingDead) {
        // The Russian labels are baked into UROVEN_SP. Transcribed in row order.
        const wchar_t *names[]={L"Сложная игра",L"Обычная игра",L"Простая игра"};
        for (int i=0;i<3;i++)
            emit(game+".difficulty."+std::to_string(i+1),names[i],std::wstring(difficultyLabels[i]));
    }
    for (int n=1;n<=5;++n)
        emit(game+".attempt."+std::to_string(n),attemptText(true,n),attemptText(false,n));
    for (bool final:{false,true}) {
        auto lines=[&](bool ru) {
            std::wstring joined;
            for (const auto &line:resultLines(ui.raisingDead,ru,final,123,45,123)) {
                check(line.size()<=40,game+" result overflow");
                glyphs(ui,line,game+".result");
                if (!joined.empty()) joined+=L" ";
                joined+=line;
            }
            return joined;
        };
        emit(game+(final?".final":".statistics"),lines(true),lines(false));
    }
    for (bool ru:{false,true}) {
        ui.setLanguage(ru?"ru":"en");
        const auto prefix=game+(ru?".ru.":".en.");
        const int w=ui.raisingDead?640:320, h=ui.raisingDead?480:200;
        for (int i=0;i<3;i++) {
            auto layer=ui.hud(100,50,w,h);
            if (i==0) ui.drawAttempt(layer,5);
            else ui.drawResult(layer,i==2,123,45,123);
            imageFile(layer,prefix+(i==0?"attempt":i==1?"result":"final"));
        }
        if (!ui.raisingDead) imageFile(ui.difficulty(1),prefix+"difficulty");
    }
}
}
int main(int argc,char **argv) try {
    if (argc!=4) return 2;
    SDL_SetMainReady();
    output=argv[3];
    catalog.open(output/"catalog.tsv");
    catalog<<"id\tru\ten\n";
    for (bool rd:{false,true}) {
        auto world=World::load(argv[rd?2:1],rd,1,1);
        audit(*world.frontend,rd?"rd":"smuta");
    }
    catalog.close();
    if (!catalog || failures) throw std::runtime_error("catalog failures "+std::to_string(failures));
} catch (const std::exception &error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
