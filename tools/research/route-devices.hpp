#pragma once
#include <set>

// First pass: quantize the route planner's requests into SDL events, then
// feed the sampled result back into the planner. Second pass: replay only
// the raw events against main.cpp. One process owns one device route.
namespace devices {
using namespace smutard;
static SDL_Joystick *pad;
static Uint32 id;
struct Event {
    enum Type { Message, Axis, Button, Update } type;
    SDL_Event message{};
    int index=0, value=0;
};
static std::vector<std::vector<Event>> packets(1);
static bool enabled;
static void issue(Event e,bool record=true) {
    if (record) packets.back().push_back(e);
    switch (e.type) {
    case Event::Message:
        if (e.message.type==SDL_MOUSEMOTION) e.message.motion.windowID=id;
        else if (e.message.type==SDL_MOUSEBUTTONDOWN || e.message.type==SDL_MOUSEBUTTONUP)
            e.message.button.windowID=id;
        else e.message.key.windowID=id;
        if (SDL_PushEvent(&e.message)!=1) throw std::runtime_error(SDL_GetError());
        break;
    case Event::Axis:
        if (SDL_JoystickSetVirtualAxis(pad,e.index,e.value)) throw std::runtime_error(SDL_GetError());
        break;
    case Event::Button:
        if (SDL_JoystickSetVirtualButton(pad,e.index,e.value)) throw std::runtime_error(SDL_GetError());
        break;
    case Event::Update: SDL_GameControllerUpdate(); break;
    }
}
static Input *dev;

static bool twin,rd,mouseDown;
static int mapIndex=1,nextSwitch=0;
static std::set<int> doors,spawns,seen,dead;
static int frames;
static bool held[SDL_NUM_SCANCODES];
static void send(SDL_Event e) {
    issue({Event::Message,e});
}
static void key(SDL_Scancode code,bool down) {
    if (held[code]==down) return;
    held[code]=down;
    SDL_Event e{};
    e.type=down?SDL_KEYDOWN:SDL_KEYUP;
    e.key.windowID=id;
    e.key.keysym.scancode=code;
    send(e);
}
static void stick(SDL_GameControllerAxis axis,float x,float y) {
    float len=std::hypot(x,y);
    float dz=dev->bindings.deadZone;
    float scale=len>0.0001f ? (dz+(1-dz)*std::min(len,1.f))/len : 0;
    for (float f:{x,y}) {
        int value=std::clamp(int(std::lround(32768*scale*f)),-32768,32767);
        issue({Event::Axis,{},axis,value});
        axis=SDL_GameControllerAxis(axis+1);
    }
}
static void pump() {
    SDL_GameControllerUpdate();
    SDL_Event e{};
    while(SDL_PollEvent(&e)) dev->handle(e);
}
static void slot(Gameplay &g,int n){
    if(n==g.weapon)return;
    if(twin){
        if (!rd && mapIndex>=3) {
            if(frames<nextSwitch) return;
            nextSwitch=frames+16;
        }
        const auto button=n>g.weapon?SDL_CONTROLLER_BUTTON_RIGHTSHOULDER:SDL_CONTROLLER_BUTTON_LEFTSHOULDER;
        issue({Event::Button,{},button,1});
        issue({Event::Update});
        issue({Event::Button,{},button,0});
        // Another slot request may be queued before the same frame's poll.
        // Commit the release too, otherwise SDL can merge the two presses.
        issue({Event::Update});
    }else{
        key(dev->bindings.weapons[n-1],true);key(dev->bindings.weapons[n-1],false);
    }
    SDL_Event e{};
    bool changed=false;
    while(SDL_PollEvent(&e)){
        dev->handle(e);
        if(e.type==SDL_CONTROLLERBUTTONDOWN && (e.cbutton.button==SDL_CONTROLLER_BUTTON_LEFTSHOULDER ||
                                               e.cbutton.button==SDL_CONTROLLER_BUTTON_RIGHTSHOULDER)){
            g.cycleWeapon(e.cbutton.button==SDL_CONTROLLER_BUTTON_LEFTSHOULDER?-1:1);changed=true;
        }
        if(e.type==SDL_KEYDOWN && e.key.keysym.scancode==dev->bindings.weapons[n-1]){
            g.selectWeaponFromInput(n);changed=true;
        }
    }
    if(!changed)throw std::runtime_error("slot input lost");
}
static InputFrame sample(InputFrame in,const View &v,const Gameplay &g,bool allowLook) {
    auto &b=dev->bindings;
    if (twin) {
        float turn=in.yawDelta/(2.8f*dt*b.stickSensitivity);
        float pitch=(v.horizon-in.horizon)/(.65f*frameHeight*dt*b.stickSensitivity);
        stick(SDL_CONTROLLER_AXIS_RIGHTX,turn,pitch);
        // Compensate for the turn during this step when steering the left stick.
        float diff=in.yawDelta-std::clamp(turn,-1.f,1.f)*(2.8f*dt*b.stickSensitivity)*.5f;
        stick(SDL_CONTROLLER_AXIS_LEFTX,in.right*cos(diff)+in.forward*sin(diff),
              -in.forward*cos(diff)+in.right*sin(diff));
        issue({Event::Button,{},b.padRun,in.run});
        issue({Event::Button,{},b.padUse,in.use});
        issue({Event::Axis,{},b.padFire,in.fire?32767:-32768});
    } else {
        const float cutoff=.38f*std::hypot(in.right,in.forward);
        key(b.forward,in.forward>cutoff);
        key(b.back,in.forward<-cutoff);
        key(b.left,in.right<-cutoff);
        key(b.right,in.right>cutoff);
        key(b.use,in.use);
        key(b.run,in.run && std::hypot(in.forward,in.right)>.65f);
        if (mouseDown!=in.fire) {
            SDL_Event button{};
            button.type=in.fire?SDL_MOUSEBUTTONDOWN:SDL_MOUSEBUTTONUP;
            button.button.windowID=id;
            button.button.button=SDL_BUTTON_LEFT;
            send(button);
            mouseDown=in.fire;
        }
        SDL_Event e{};
        e.type=SDL_MOUSEMOTION;
        e.motion.windowID=id;
        e.motion.xrel=std::lround(in.yawDelta*400);
        e.motion.yrel=std::lround((v.horizon-in.horizon)/(.0015*frameHeight));
        send(e);
    }
    pump();
    return dev->sample(dt,frameHeight,allowLook && g.health && !g.awaitingUse());
}
static void observe(const Gameplay &g,const World &w) {
    ++frames;
    packets.emplace_back();
    for(auto &e:g.soundEvents) {
        if(e.source.role==SoundSource::Door && e.action==SoundEvent::Continue) doors.insert(e.source.id);
        if(e.source.role==SoundSource::Wake)seen.insert(e.source.id);
        if(e.source.role==SoundSource::Death)dead.insert(e.source.id);
    }
    for(size_t n=0;n<w.objects->items.size();++n) {
        auto &o=w.objects->items[n];
        if(o.kind==9 && o.hidden && g.active[n]) spawns.insert(o.symbol);
    }
}
static int device;
static void open(SDL_Window *w) {
    id=SDL_GetWindowID(w);
    device=SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER,6,16,0);
    if (device<0 || !(pad=SDL_JoystickOpen(device))) throw std::runtime_error(SDL_GetError());
}
static void close() {
    SDL_JoystickClose(pad);
    SDL_JoystickDetachVirtual(device);
    pad=nullptr;
}
static void focus(SDL_Event &e) {
    e={}; e.type=SDL_WINDOWEVENT; e.window.windowID=id; e.window.event=SDL_WINDOWEVENT_FOCUS_GAINED;
}
static int poll(SDL_Event *e,size_t frame) {
    static bool focused=false;
    static size_t sent=0;
    if (!focused) { focus(*e); focused=true; return 1; }
    if (frame==sent) {
        for(auto event:packets.at(sent++)) issue(event,false);
        SDL_GameControllerUpdate();
    }
    return SDL_PollEvent(e);
}
static void hints() {
    for(auto name:{"SDL_XINPUT_ENABLED","SDL_JOYSTICK_HIDAPI","SDL_JOYSTICK_RAWINPUT","SDL_JOYSTICK_WGI","SDL_DIRECTINPUT_ENABLED"})
        SDL_SetHint(name,"0");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS,"1");
}
static void plan(const char *dir,bool raisingDead,bool controller,int last,const char *routes) {
    enabled=true; twin=controller; rd=raisingDead;
    SDL_SetMainReady();
    hints();
    if (SDL_Init(SDL_INIT_VIDEO|SDL_INIT_GAMECONTROLLER)) throw std::runtime_error(SDL_GetError());
    auto *win=SDL_CreateWindow("route",0,0,320,240,SDL_WINDOW_HIDDEN);
    if (!win) throw std::runtime_error(SDL_GetError());
    open(win);
    {
        Input input(win);
        dev=&input;
        SDL_Event gain;
        focus(gain);
        input.handle(gain);
        pump();
        sampleFrame=sample;
        routeInput=dev;
        sampleSlot=slot;
        recordSlot=nullptr;
        delaySDL=twin?4:2;
        toleranceSDL=twin?.05f:.17f;
        keyboardRoute=!twin;
        smutaPadRoute=twin && !rd && last>1;
        auto game=firstLevel(dir,rd);
        std::cout<<"SDL route frames "<<frames<<" doors "<<doors.size()<<" group "<<spawns.size()
                 <<" lives "<<game.lives<<" awake "<<seen.size()<<" dead "<<dead.size()<<" keys "<<game.keys<<" HP "<<game.health<<std::endl;
        if (!game.exitReached || !seen.count(rd?63:218) || dead.empty() || spawns.size()!=(rd?65:7) ||
            (!rd && (doors.size()!=5 || game.keys!=7))) throw std::runtime_error("Missing encounters");
        for(int level=2;level<=last;++level) {
            // Gameplay input is cleared when the results screen closes.
            mapIndex=level;
            input.clearHeld();
            input.centerView();
            std::fill_n(held,SDL_NUM_SCANCODES,false);
            mouseDown=false;
            doors.clear(); spawns.clear(); seen.clear(); dead.clear();
            const auto path=std::filesystem::path(routes)/
                (std::string(rd?"rd-":"smuta-")+std::to_string(level)+"-1.txt");
            game=followRoute(dir,rd,level,1,path,game);
            std::cout<<"SDL level "<<level<<" frames "<<frames<<" doors "<<doors.size()
                     <<" group "<<spawns.size()<<" lives "<<game.lives<<" awake "<<seen.size()<<" dead "<<dead.size()
                     <<" keys "<<game.keys<<" HP "<<game.health<<std::endl;
        }
        dev=routeInput=nullptr;
        sampleFrame=nullptr;
        sampleSlot=nullptr;
    }
    close();
    SDL_DestroyWindow(win);
    SDL_Quit();
    hints();
}
} // namespace devices
