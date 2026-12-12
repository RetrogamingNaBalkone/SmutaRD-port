#include "frontend.hpp"
#include "objects.hpp"
#include "scene.hpp"
#include <iostream>
using namespace smutard;
int main(int argc,char **argv){
 SDL_SetMainReady();
 if(SDL_Init(SDL_INIT_VIDEO)<0)return 1;
 for(bool rd:{false,true}){
  auto w=World::load(argv[rd+1],rd,1);
  int width=rd?640:1024,height=rd?480:768;
  Scene s=makeScene(w);
  s.scale=rd?26.f/32.f:1.f;
  auto hud=w.frontend->hud(75,100,rd?640:320,rd?480:200,{});
  auto sight=w.frontend->scaledSight(width,height,s.scale);
  s.overlay=&hud;
  s.sight=&sight;
  s.overlayRevision=s.sightRevision=1;
  for(int mode=0;mode<3;mode++){
   View camera{w.spawnX,w.spawnY,w.eyeHeight,0,0};
   SDL_GL_ResetAttributes();
   SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION,2);
   SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION,mode==2?0:1);
   SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK,mode==2?SDL_GL_CONTEXT_PROFILE_ES:0);
   SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE,24);
   SDL_Window *win=SDL_CreateWindow("test",0,0,width,height,SDL_WINDOW_HIDDEN|(mode?SDL_WINDOW_OPENGL:0));
   if(!win){std::cerr<<SDL_GetError();return 1;}
   auto renderer=mode?opengl(win,s,mode==2):software(win,width,height);
   for(int step=0;step<3;++step){
    s.damageFlash=step==1;
    renderer->draw(s,camera,"build/windows/damage-"+std::string(rd?"rd":"smuta")+
      "-"+std::to_string(mode)+"-"+std::to_string(step)+".bmp");
   }
   renderer.reset();
   SDL_DestroyWindow(win);
  }
 }
 SDL_Quit();
}
