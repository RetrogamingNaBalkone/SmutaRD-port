#include "static_geometry.hpp"
#include "frame_stages.hpp"
#define SDL_USE_BUILTIN_OPENGL_DEFINITIONS
#include <SDL_opengles2.h>
#include <algorithm>
#include <cmath>
#include <stdexcept>
#ifdef SMUTARD_PROFILE_GL
#include "gl_metrics.hpp"
#endif

namespace {
#define GL_FUNCTIONS(X)                                                                                      \
    X(CreateShader, CREATESHADER)                                                                            \
    X(ShaderSource, SHADERSOURCE) X(CompileShader, COMPILESHADER) X(GetShaderiv, GETSHADERIV)                \
        X(GetShaderInfoLog, GETSHADERINFOLOG) X(DeleteShader, DELETESHADER) X(CreateProgram, CREATEPROGRAM)  \
            X(AttachShader, ATTACHSHADER) X(LinkProgram, LINKPROGRAM) X(GetProgramiv, GETPROGRAMIV)          \
                X(UseProgram, USEPROGRAM) X(BindAttribLocation, BINDATTRIBLOCATION) X(                       \
                    GetUniformLocation, GETUNIFORMLOCATION) X(Uniform4f, UNIFORM4F) X(Uniform2f, UNIFORM2F) X(Uniform1f, UNIFORM1F)  \
                    X(Uniform1i, UNIFORM1I) X(GenBuffers, GENBUFFERS) X(BindBuffer, BINDBUFFER)              \
                        X(BufferData, BUFFERDATA) X(EnableVertexAttribArray, ENABLEVERTEXATTRIBARRAY)        \
                            X(DisableVertexAttribArray, DISABLEVERTEXATTRIBARRAY) X(VertexAttribPointer, VERTEXATTRIBPOINTER) X(ActiveTexture, ACTIVETEXTURE)      \
                                X(GenTextures, GENTEXTURES) X(BindTexture, BINDTEXTURE)                      \
                                    X(TexImage2D, TEXIMAGE2D) X(TexParameteri, TEXPARAMETERI)                \
                                        X(Viewport, VIEWPORT) X(ClearColor, CLEARCOLOR) X(Clear, CLEAR)      \
                                            X(Scissor, SCISSOR) X(Enable, ENABLE) X(Disable, DISABLE)        \
                                                X(DepthFunc, DEPTHFUNC) X(DepthMask, DEPTHMASK) X(CopyTexSubImage2D, COPYTEXSUBIMAGE2D) X(DrawArrays, DRAWARRAYS) X(ReadPixels, READPIXELS)

struct Gl {
#define MEMBER(name, type) PFNGL##type##PROC name = nullptr;
    GL_FUNCTIONS(MEMBER)
#undef MEMBER
    Gl() {
#define LOAD(name, type)                                                                                     \
    name = reinterpret_cast<PFNGL##type##PROC>(SDL_GL_GetProcAddress("gl" #name));                           \
    if (!name)                                                                                               \
        throw std::runtime_error("Missing GL function gl" #name);
        GL_FUNCTIONS(LOAD)
#undef LOAD
    }
};
struct Context {
    SDL_GLContext value;
    explicit Context(SDL_Window *window) : value(SDL_GL_CreateContext(window)) {
        if (!value)
            throw std::runtime_error(SDL_GetError());
    }
    ~Context() { SDL_GL_DeleteContext(value); }
};
#ifdef SMUTARD_PROFILE_GL
// Only the campaign test counts calls. The sprite coverage mask uses A8.
struct MeasuredGl : Gl {
    void DrawArrays(GLenum mode, GLint first, GLsizei count) {
        ++smutard::glMetrics.calls;
        Gl::DrawArrays(mode,first,count);
    }
    void BufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage) {
        if (data) smutard::glMetrics.bufferBytes += size;
        Gl::BufferData(target,size,data,usage);
    }
    void TexImage2D(GLenum target, GLint level, GLint internal, GLsizei w, GLsizei h,
                    GLint border, GLenum format, GLenum type, const void *data) {
        if (data) smutard::glMetrics.textureBytes += std::uint64_t(w)*h*(format==GL_ALPHA?1:4);
        Gl::TexImage2D(target,level,internal,w,h,border,format,type,data);
    }
    void CopyTexSubImage2D(GLenum target, GLint level, GLint dx, GLint dy, GLint x, GLint y,
                           GLsizei w, GLsizei h) {
        smutard::glMetrics.copiedPixels += std::uint64_t(w)*h;
        Gl::CopyTexSubImage2D(target,level,dx,dy,x,y,w,h);
    }
};
#endif
class Hardware final : public Backend {
    SDL_Window *window;
    Context context;
#ifdef SMUTARD_PROFILE_GL
    MeasuredGl gl;
#else
    Gl gl;
#endif
    GLint camera, lens, overlayMode, viewportScale, scroll, lightSettings, layerOrigin, layerSize;
    GLint panelInfo;
    GLint backdropSize, spriteDepth, spriteRect, spriteSample, spriteTexel;
    GLint maskArea;
    std::vector<std::uint8_t> occlusion;
    int copyWidth = 0, copyHeight = 0;
    GLuint overlayBuffer{}, overlayTexture{}, fpsTexture{}, sightTexture{}, handTexture{};
    unsigned uploadedRevision = 0, uploadedFps = 0, uploadedSight = 0, uploadedHand = 0;
    struct Batch {
        GLuint texture, buffer;
        GLsizei count;
        std::vector<size_t> walls, planes;
    };
    std::vector<Batch> batches;
    GLuint shader(GLenum kind, const char *text) {
        auto id = gl.CreateShader(kind);
        gl.ShaderSource(id, 1, &text, nullptr);
        gl.CompileShader(id);
        GLint ok;
        gl.GetShaderiv(id, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            char log[4096] = {};
            gl.GetShaderInfoLog(id, sizeof(log), nullptr, log);
            gl.DeleteShader(id);
            throw std::runtime_error(log);
        }
        return id;
    }
    std::vector<std::uint32_t> rgba;
    void upload(int width, int height, const std::vector<std::uint32_t> &pixels) {
        rgba.resize(pixels.size());
        // Convert ARGB words to RGBA bytes without relying on GL_BGRA support.
        for (size_t i = 0; i < pixels.size(); ++i) {
            const auto p = pixels[i];
            rgba[i] = SDL_SwapLE32((p & 0xff00ff00u) | ((p & 255u) << 16) | ((p >> 16) & 255u));
        }
        gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
    }
    void attributes() {
        gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                               reinterpret_cast<void *>(offsetof(Vertex, horizontal)));
        gl.VertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(Vertex), nullptr);
        gl.VertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vertex),
                               reinterpret_cast<void *>(offsetof(Vertex, u)));
    }
    // Each face carries its own integer column origin and 16.16 increments.
    // Send all visible spans for a material in one draw, including sliding panels.
    struct SpanVertex {
        float x, y, depth, originX, shiftY, lastV, mode;
        float start[4], step[4];
    };
    GLuint spanBuffer{};
    std::vector<SpanVertex> stream;

    smutard::PlaneRows rows;
    smutard::VisibleGeometry visible;
    void drawPlanes(const Scene &scene, size_t id, const Batch &batch,
                    const smutard::Projection &projection,
                    SDL_Rect frame, int mx, int my, std::array<float,2> offset, const smutard::Lighting &light) {
        const auto &mat = scene.materials[id];
        const int vw = frame.w - 2*mx, vh = frame.h - 2*my;
        const int size = mat.width, shift = size == 64 ? 6 : size == 128 ? 7 : 8;
        const float sx = std::round(offset[0]*size), sy = std::round(offset[1]*size);
        stream.clear();
        auto span = [&](int left, int right, int y, float inv, int level,
                        int u, int v, int du, int dv, int extend) {
            // In the packed loop V occupies the low word. A carry increments U.
            const bool packed = light.indexed || level == 32;
            auto pack = [shift](int a, int b) {
                return (std::uint32_t(a >> shift) << 16) | std::uint16_t(b >> shift);
            };
            auto uv = pack(u,v);
            const auto delta = pack(du,dv);
            // Bound both 16-bit products to the 24-bit float significand.
            // A negative V increment is near 65536 when packed, so a long
            // scanline otherwise loses low bits even at shallow angles.
            const int length = packed ? 256 : right-left+1;
            for (int x=left; x<=right; x+=length) {
                const int next = std::min(x+length,right+1);
                SpanVertex start{2.f*(x-mx)/vw-1, 1-2.f*(y+.5f-my)/vh, std::min(inv,4.f),
                                 float(frame.x+x), 0, float(level), -4.f,
                                 {packed ? float(uv>>16) : u/65536.f,
                                  packed ? float(uv&65535u) : v/65536.f,sx,sy},
                                 {packed ? float(delta>>16) : du/65536.f,
                                  packed ? float(delta&65535u) : dv/65536.f,
                                  packed ? size/65536.f : 0.f,0}};
                auto end = start;
                end.x = 2.f*(next-mx)/vw-1;
                stream.push_back(start);
                stream.push_back(end);
                if (extend) {
                    start.y = end.y = 1-2.f*(y+extend+.5f-my)/vh;
                    stream.push_back(start);
                    stream.push_back(end);
                }
                uv += delta * length;
            }
        };
        for (auto range : visible.select(scene, id, batch.planes.size(), smutard::VisibleGeometry::List::Planes))
            for (size_t i = range.first; i < range.end; ++i)
                projection.projectPlane(rows, light, mat, &mat.triangles[batch.planes[i]], frame.w, frame.h, mx, my, span);
        submit(mat, batch, projection, frame, GL_LINES);
    }

    void drawWalls(const Scene &scene, size_t id, const Batch &batch,
                    const smutard::Projection &projection,
                   SDL_Rect frame, int mx, int my, std::array<float,2> offset, bool panel) {
        const auto &mat = scene.materials[id];
        const int vw = frame.w - 2 * mx, vh = frame.h - 2 * my;
        stream.clear();
        const auto count = panel ? mat.triangles.size()/6 : batch.walls.size();
        for (auto range : visible.select(scene, id, count, smutard::VisibleGeometry::List::Walls)) {
            for (size_t j=range.first; j<range.end; ++j) {
                const auto *quad = &mat.triangles[panel ? j*6 : batch.walls[j]];
                const auto face = projection.projectWall(mat, quad, frame.w, mx, offset);
                if (!face) continue;
                const auto &a = face->a, &b = face->b;
                const int span = face->span;
                const int top = std::min(a.top, b.top) - 1, end = std::max(a.bottom, b.bottom) + 2;
                if (end <= my || top >= frame.h - my) continue;
                // Depth is linear in inverse distance at pixel centres.
                const float left = float(projection.units) / a.z, right = float(projection.units) / b.z;
                const float halfStep = (right - left) * .5f / span;
                auto edge = [&](int x,int y,float inv) {
                    return SpanVertex{2.f*(x-mx)/vw-1, 1-2.f*(y-my)/vh, std::min(4.f,inv),
                        float(frame.x+a.x),float(face->sy),float(face->lastV),panel ? -2.f : -3.f,
                        {float(a.top-1),float(a.bottom+1),float(a.u+face->sx),float(a.z)},
                        {face->dt/65536.f,face->db/65536.f,face->du/65536.f,face->dz/65536.f}};
                };
                auto strip = [&](int x0,int x1,float d0,float d1) {
                    if (x0>=x1 || x1<=mx || x0>=frame.w-mx) return;
                    auto tl=edge(x0,top,d0), tr=edge(x1,top,d1);
                    auto bl=edge(x0,end,d0), br=edge(x1,end,d1);
                    stream.insert(stream.end(),{tl,bl,tr,tr,bl,br});
                };
                if (a.z!=b.z) {
                    // Neighbouring faces both cover their shared endpoint. Two
                    // interpolated depths can round differently there, reversing
                    // the draw order. Give each end column its exact depth.
                    strip(a.x,a.x+1,left,left);
                    strip(a.x+1,b.x,left+halfStep,right-halfStep);
                    strip(b.x,b.x+1,right,right);
                } else {
                    strip(a.x,b.x+1,left-halfStep,right+halfStep);
                }
            }
        }
        submit(mat, batch, projection, frame, GL_TRIANGLES);
    }
    void submit(const Material &mat, const Batch &batch, const smutard::Projection &projection,
                SDL_Rect frame, GLenum primitive) {
        if (stream.empty()) return;
        SMUTARD_STAGE(submit);
        gl.BindTexture(GL_TEXTURE_2D,batch.texture);
        gl.BindBuffer(GL_ARRAY_BUFFER,spanBuffer);
        gl.BufferData(GL_ARRAY_BUFFER,stream.size()*sizeof(SpanVertex),stream.data(),GL_STREAM_DRAW);
        gl.EnableVertexAttribArray(3);
        gl.EnableVertexAttribArray(4);
        auto attr = [&](GLuint index, int size, size_t byte) {
            gl.VertexAttribPointer(index,size,GL_FLOAT,GL_FALSE,sizeof(SpanVertex),reinterpret_cast<void *>(byte));
        };
        attr(0,3,0);
        attr(1,2,offsetof(SpanVertex,originX));
        attr(2,2,offsetof(SpanVertex,lastV));
        attr(3,4,offsetof(SpanVertex,start));
        attr(4,4,offsetof(SpanVertex,step));
        gl.Uniform4f(panelInfo,mat.width,mat.height,frame.y+frame.h,projection.units);
        gl.DrawArrays(primitive,0,static_cast<GLsizei>(stream.size()));
        gl.DisableVertexAttribArray(3);
        gl.DisableVertexAttribArray(4);
        SMUTARD_STAGE(geometry);
    }
    // Only earlier, closer sprites can hide this sprite. Build a coverage
    // mask for overlapping columns, retaining the native depth-cell layout.
    // Wall depth, texture lookup, lighting and blending remain on the GPU.
    void spriteMask(const Scene &scene,const Scene::Billboard &b,SDL_Rect frame,int mx,int my) {
        const bool indexed=scene.lighting->indexed;
        const int span=indexed?2:1, right=frame.w-mx, bottom=frame.h-my-int(!indexed);
        const auto r=b.raster(indexed);
        const int top=std::max(my,r.y);
        const int x0=std::max(mx,r.x)/span, x1=(std::min(right,r.x+r.w)+span-1)/span;
        const int y0=top/2, y1=y0+(std::min(bottom,r.y+r.h)-top+1)/2;
        const int pitch=(x1-x0+3)&~3;
        occlusion.clear();
        for (const auto &prior:scene.billboards) {
            if (&prior==&b) break;
            if (prior.depth>=b.depth) continue;
            const auto a=prior.raster(indexed);
            const int bias=std::max(my,a.y)&1;
            const int l=std::max({mx,a.x,x0*span}), h=std::min({right,a.x+a.w,x1*span});
            const int t=std::max({my,a.y,y0*2+bias}), end=std::min({bottom,a.y+a.h,y1*2+bias});
            if (l>=h || t>=end) continue;
            if (occlusion.empty()) occlusion.resize(pitch*(y1-y0));
            const auto &m=scene.materials[prior.material];
            const int dx=prior.stepX(m.width), dy=prior.stepY(m.height);
            for (int y=t;y<end;++y) {
                const int ty=(32768+(y-a.y)*dy)>>16;
                auto *row=occlusion.data()+((y-bias)/2-y0)*pitch;
                for (int x=l;x<h;++x) {
                    const int tx=(32768+(x-a.x)*dx)>>16;
                    if (m.pixels[ty*m.width+tx]>>24) row[x/span-x0]=255;
                }
            }
        }
        if (occlusion.empty()) {
            gl.Uniform4f(maskArea,0,0,0,0);
            return;
        }
        gl.ActiveTexture(GL_TEXTURE4);
        gl.TexImage2D(GL_TEXTURE_2D,0,GL_ALPHA,pitch,y1-y0,0,GL_ALPHA,GL_UNSIGNED_BYTE,occlusion.data());
        gl.ActiveTexture(GL_TEXTURE0);
        gl.Uniform4f(maskArea,frame.x+x0*span,frame.y+frame.h-top,1.f/(pitch*span),.5f/(y1-y0));
    }
    void clear(std::uint32_t argb, GLbitfield mask) {
        gl.ClearColor(float((argb >> 16) & 255) / 255, float((argb >> 8) & 255) / 255,
                      float(argb & 255) / 255, 0);
        gl.Clear(mask);
    }

  public:
    Hardware(SDL_Window *win, const Scene &scene, bool es) : window(win), context(win) {
        const char *vertex = R"(
attribute vec3 position;
attribute vec2 uv;
attribute vec2 surface;
uniform vec4 camera;
uniform vec2 lens;
uniform vec4 viewportScale;
uniform vec4 spriteRect;
uniform float spriteDepth;
attribute vec4 columnStart, columnStep;
uniform vec2 scroll;
uniform int overlayMode;
varying vec2 coord;
varying vec3 depthSurface;
varying vec4 panelStart, panelStep;
void main(){
    panelStart=columnStart;
    panelStep=columnStep;
    if(surface.y < -1.5) {
        gl_Position=vec4(position.xy,1.0-0.5*position.z,1.0);
        depthSurface=vec3(surface.x,surface.y,-1.0);
        coord=uv;
        return;
    }
    vec2 delta=position.xy-camera.xy;
    vec2 forward=vec2(cos(camera.w),sin(camera.w));
    float d=dot(delta,forward);
    float side=dot(delta,vec2(forward.y,-forward.x));
    // Align continuous planes with the integer wall origin and pixel centres.
    gl_Position=vec4(side*.8*viewportScale.x+viewportScale.z*d,
                     ((position.z-camera.z)*lens.x-lens.y*d)*viewportScale.y+viewportScale.w*d,d-0.5,d);
    // Sprites already have screen bounds. Keep w=1 and their light level constant.
    if(surface.y>=0.0) gl_Position=vec4(mix(spriteRect.xy,spriteRect.zw,uv),1.0-0.5/spriteDepth,1.0);
    if(overlayMode!=0) gl_Position=vec4(position.xy,0.0,1.0);
    depthSurface=vec3(d,surface);
    coord=overlayMode!=0 ? uv : uv+scroll;
})";
        std::string fragment = (es ? "precision highp float;\n" : "");
        fragment += R"(
varying vec2 coord;
varying vec3 depthSurface;
varying vec4 panelStart, panelStep;
uniform sampler2D tex;
uniform sampler2D lightMap;
uniform sampler2D blendMap;
uniform sampler2D backdrop;
uniform sampler2D occlusion;
uniform vec4 maskArea;
uniform vec2 backdropSize;
uniform vec4 spriteSample;
uniform vec2 spriteTexel;
uniform vec4 light; // edge, step (in cells), indexed flag, damage palette
uniform vec2 layerOrigin;
uniform vec4 layerSize;
uniform vec4 panelInfo; // texture extent, screen origin Y, world units per cell
vec3 expand565(vec3 v) {
    return (v*vec3(8.0,4.0,8.0)+floor(v/vec3(4.0,16.0,4.0)))/255.0;
}
uniform int overlayMode;
void main(){
    if(overlayMode==2) {
        vec2 p=floor(vec2(gl_FragCoord.x-layerOrigin.x,layerOrigin.y-gl_FragCoord.y));
        if(mod(p.y,2.0)>0.5 || mod(p.x+floor(p.y/2.0),2.0)<0.5) discard;
        gl_FragColor=vec4(198.0/255.0,0.0,0.0,1.0);
        return;
    }
    vec2 sampleUV=fract(coord);
    float depth=depthSurface.x;
#ifndef LIMITED_PRECISION
    if(depthSurface.y < -3.5) {
        float n=floor(gl_FragCoord.x-coord.x);
        vec2 st=panelStart.xy+panelStep.xy*n;
        if(panelStep.z>0.0) {
            st.x+=floor(st.y/65536.0);
            st*=panelStep.z;
        }
        sampleUV=(mod(floor(st)+panelStart.zw,panelInfo.xy)+0.5)/panelInfo.xy;
    } else
#endif
    if(depthSurface.y < -1.5) {
        // Screen-space columns retain the original projected width as
        // a panel slides. Depth testing remains perspective correct.
        vec2 p=floor(vec2(gl_FragCoord.x-coord.x,panelInfo.z-gl_FragCoord.y));
        vec4 bias=vec4(0.0,0.0,0.5,0.0);
#ifdef LIMITED_PRECISION
        vec4 column=panelStart+floor(panelStep*p.x+bias);
#else
        // Split the Q16 slope before multiplying. For example, 285*159126
        // rounded to float becomes 692 instead of 691 after shifting.
        vec4 coarse=floor(panelStep*256.0)/256.0;
        vec4 base=coarse*p.x;
        vec4 column=panelStart+floor(base)+floor(fract(base)+(panelStep-coarse)*p.x+bias);
#endif
        if(p.y<column.x || p.y>column.y || column.x>=column.y) discard;
        float rowOffset=p.y-column.x;
#ifdef LIMITED_PRECISION
        float row=floor(rowOffset*(depthSurface.x/(column.y-column.x))+0.5);
#else
        // Divide in base 256 so the numerator stays exact. A single
        // float division can round 416*65536/447 up to the next integer.
        float span=column.y-column.x;
        float numerator=depthSurface.x*256.0;
        float high=floor(numerator/span);
        float remainder=(numerator-high*span)*256.0;
        float low=floor(remainder/span);
        // A reciprocal multiply can round an exact quotient down twice
        // (RD 10, 66 texels over 264 rows). Allow a carry of 256 here.
        low+=step((low+1.0)*span,remainder)-step(remainder+1.0,low*span);
        // Keep the product split too. A result just below a half texel
        // (e.g. 403.4999847) must round down even beyond row 256.
        float major=rowOffset*high/256.0;
        float row=floor(major)+floor(fract(major)+rowOffset*low/65536.0+0.5);
#endif
        vec2 texel=vec2(column.z,row+coord.y);
        if(depthSurface.y < -2.5) texel=mod(texel,panelInfo.xy);
        else if(min(texel.x,texel.y)<0.0 || any(greaterThanEqual(texel,panelInfo.xy))) discard;
        sampleUV=(texel+0.5)/panelInfo.xy;
        depth=column.w/panelInfo.w;
    }
    if(overlayMode==3) {
        // The HUD and menu sample from the top left of each destination
        // pixel. Match software's integer division, including at exact edges.
        vec2 p=floor(vec2(gl_FragCoord.x-layerOrigin.x,layerOrigin.y-gl_FragCoord.y));
        // The remainder in source pixels is a multiple of 1/extent.
        // Bias by half a remainder step to avoid rounding down at a tie.
        vec2 texel=floor(p*(layerSize.xy/layerSize.zw)+0.5/layerSize.zw);
        sampleUV=(texel+0.5)/layerSize.xy;
    }
    if(overlayMode==0 && depthSurface.z>=0.0) {
        if(maskArea.z>0.0 && texture2D(occlusion,(gl_FragCoord.xy-maskArea.xy)*maskArea.zw*vec2(1.0,-1.0)).a>0.5) discard;
        vec2 delta=floor((gl_FragCoord.xy-spriteSample.xy)*vec2(1.0,-1.0));
        vec2 texel=floor(delta*spriteSample.zw+0.5);
        sampleUV=(texel+0.5)*spriteTexel;
    }
    vec4 c=texture2D(tex,sampleUV);
    if(c.a<0.5) discard;
    if(overlayMode==0) {
        float row=floor(max(0.0,depth-light.x)/light.y);
        float spriteLevel=floor((depthSurface.y < -3.5 ? depthSurface.x : depthSurface.z)+0.5);
        bool mixed=backdropSize.x>0.0;
        vec4 bg=vec4(0.0);
        if(mixed) bg=texture2D(backdrop,gl_FragCoord.xy/backdropSize);
        if(mixed && light.z>0.5) {
            c=texture2D(blendMap,(vec2(bg.a,c.r)*255.0+0.5)/256.0);
        } else if(light.z>0.5) {
            if(spriteLevel>=0.0) row=spriteLevel;
            if(depthSurface.y>0.5) row=max(0.0,floor(depthSurface.x/light.y)-floor(light.x/light.y));
            c=texture2D(lightMap,vec2((c.r*255.0+0.5)/256.0,(min(row,31.0)+0.5)/32.0));
        } else if(spriteLevel>=0.0 ? spriteLevel<32.0 : depth>light.x) {
            float amount=spriteLevel>=0.0 ? spriteLevel : (row>=32.0?max(0.0,depthSurface.y):max(0.0,31.0-row));
            vec3 bits=vec3(31.0,63.0,31.0);
            vec3 shaded=floor(floor(c.rgb*bits+0.5)*amount/32.0);
            c.rgb=expand565(shaded);
        }
        if(mixed && light.z<0.5) {
            vec3 bits=vec3(31.0,63.0,31.0);
            vec3 f=floor(floor(c.rgb*bits+0.5)*0.5);
            vec3 b=floor(floor(bg.rgb*bits+0.5)*0.5);
            c.rgb=expand565(f+floor((f+b)*0.5));
        }
    }
    if(light.w>0.5) {
        vec3 p=floor((c.rgb*255.0+0.5)/4.0);
        p.r=min(63.0,p.r+floor(p.r/2.0));
        p.gb-=floor(p.gb/4.0);
        c.rgb=p*(4.0/255.0);
    }
    gl_FragColor=c;
})";
        auto vs = shader(GL_VERTEX_SHADER, vertex);
        GLuint fs;
        bool precise = true;
        try {
            // Some ES2 drivers accept highp without defining GL_FRAGMENT_PRECISION_HIGH.
            fs = shader(GL_FRAGMENT_SHADER, fragment.c_str());
        } catch (const std::runtime_error &) {
            if (!es) throw;
            precise = false;
            fragment.replace(fragment.find("highp"),5,"mediump");
            fragment.insert(0,"#define LIMITED_PRECISION\n");
            fs = shader(GL_FRAGMENT_SHADER, fragment.c_str());
        }
        auto program = gl.CreateProgram();
        gl.AttachShader(program, vs);
        gl.AttachShader(program, fs);
        gl.BindAttribLocation(program, 0, "position");
        gl.BindAttribLocation(program, 1, "uv");
        gl.BindAttribLocation(program, 2, "surface");
        gl.BindAttribLocation(program, 3, "columnStart");
        gl.BindAttribLocation(program, 4, "columnStep");
        gl.LinkProgram(program);
        GLint ok;
        gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
        if (!ok)
            throw std::runtime_error("Scene shader link failed");
        gl.DeleteShader(vs);
        gl.DeleteShader(fs);
        gl.UseProgram(program);
        camera = gl.GetUniformLocation(program, "camera");
        lens = gl.GetUniformLocation(program, "lens");
        gl.Enable(GL_DEPTH_TEST);
        gl.EnableVertexAttribArray(0);
        gl.EnableVertexAttribArray(1);
        gl.EnableVertexAttribArray(2);
        gl.GenBuffers(1,&spanBuffer);
        std::vector<Vertex> remaining;
        for (const auto &m : scene.materials) {
            Batch b{};
            gl.GenBuffers(1, &b.buffer);
            gl.BindBuffer(GL_ARRAY_BUFFER, b.buffer);
            const auto *vertices=&m.triangles;
            if (batches.size()<scene.dynamicStart) {
                remaining.clear();
                for (size_t i=0; i<m.triangles.size();) {
                    const auto &v=m.triangles[i];
                    if (precise && i+5<m.triangles.size() && v.horizontal>0 && m.width==m.height &&
                        (m.width==64 || m.width==128 || m.width==256)) {
                        b.planes.push_back(i);
                        i+=6;
                    } else if (i+5<m.triangles.size() && v.horizontal==0 && v.u==1 && m.triangles[i+1].u==0) {
                        b.walls.push_back(i);
                        i+=6;
                    } else {
                        const auto end=std::min(i+3,m.triangles.size());
                        remaining.insert(remaining.end(),m.triangles.begin()+i,m.triangles.begin()+end);
                        i=end;
                    }
                }
                vertices=&remaining;
            }
            b.count=static_cast<GLsizei>(vertices->size());
            gl.BufferData(GL_ARRAY_BUFFER, vertices->size()*sizeof(Vertex), vertices->data(), GL_STATIC_DRAW);
            gl.GenTextures(1, &b.texture);
            gl.BindTexture(GL_TEXTURE_2D, b.texture);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            if (scene.lighting->indexed) {
                std::vector<std::uint32_t> indices(m.pixels.size());
                for (size_t i = 0; i < indices.size(); ++i)
                    indices[i] = (m.pixels[i] & 0xff000000u) | (std::uint32_t(m.indices[i]) << 16);
                upload(m.width, m.height, indices);
            } else
                upload(m.width, m.height, m.pixels);
            batches.push_back(std::move(b));
        }
        const auto &light = *scene.lighting;
        panelInfo = gl.GetUniformLocation(program, "panelInfo");
        layerOrigin = gl.GetUniformLocation(program, "layerOrigin");
        layerSize = gl.GetUniformLocation(program, "layerSize");
        lightSettings = gl.GetUniformLocation(program, "light");
        scroll = gl.GetUniformLocation(program, "scroll");
        GLuint lookup;
        gl.GenTextures(1, &lookup);
        gl.ActiveTexture(GL_TEXTURE1);
        gl.BindTexture(GL_TEXTURE_2D, lookup);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        // Preserve the shaded palette index in framebuffer alpha for the next sprite.
        std::vector<std::uint32_t> colors(light.lut.begin(),light.lut.end());
        if (light.indexed)
            for (size_t i=0; i<colors.size(); ++i)
                colors[i]=(colors[i]&0xffffffu) | (std::uint32_t(light.shadeIndices[i])<<24);
        upload(256,32,colors);
        spriteDepth = gl.GetUniformLocation(program, "spriteDepth");
        spriteRect = gl.GetUniformLocation(program, "spriteRect");
        spriteSample = gl.GetUniformLocation(program, "spriteSample");
        spriteTexel = gl.GetUniformLocation(program, "spriteTexel");
        backdropSize = gl.GetUniformLocation(program, "backdropSize");
        maskArea=gl.GetUniformLocation(program,"maskArea");
        gl.Uniform1i(gl.GetUniformLocation(program,"occlusion"),4);
        for (int unit : {2,3,4}) {
            gl.ActiveTexture(GL_TEXTURE0+unit);
            gl.GenTextures(1,&lookup);
            gl.BindTexture(GL_TEXTURE_2D,lookup);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
            if (unit==2 && light.indexed) {
                std::vector<std::uint32_t> map;
                for (auto index : light.blendIndices)
                    map.push_back((light.paletteColors[index]&0xffffffu) | (std::uint32_t(index)<<24));
                upload(256,256,map);
            } else upload(1,1,{0});
        }
        gl.Uniform1i(gl.GetUniformLocation(program, "blendMap"), 2);
        gl.Uniform1i(gl.GetUniformLocation(program, "backdrop"), 3);
        gl.Uniform1i(gl.GetUniformLocation(program, "lightMap"), 1);
        gl.ActiveTexture(GL_TEXTURE0);
        overlayMode = gl.GetUniformLocation(program, "overlayMode");
        viewportScale = gl.GetUniformLocation(program, "viewportScale");
        for (auto *texture : {&overlayTexture, &fpsTexture, &sightTexture, &handTexture}) {
            gl.GenTextures(1, texture);
            gl.BindTexture(GL_TEXTURE_2D, *texture);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
            gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        }
        Vertex screen[] = {{-1, 1, 0, 0, 0}, {1, 1, 0, 1, 0}, {-1, -1, 0, 0, 1}, {1, -1, 0, 1, 1}};
        gl.GenBuffers(1, &overlayBuffer);
        gl.BindBuffer(GL_ARRAY_BUFFER, overlayBuffer);
        gl.BufferData(GL_ARRAY_BUFFER, sizeof(screen), screen, GL_STATIC_DRAW);
        vsync = SDL_GL_SetSwapInterval(1) == 0 && SDL_GL_GetSwapInterval() == 1;
        if (!vsync) SDL_Log("VSync unavailable for GL: %s", SDL_GetError());
    }
    int height() const override {
        int w, h;
        SDL_GL_GetDrawableSize(window, &w, &h);
        return std::max(1, gameViewport(w, h).h);
    }
    void drawWorld(const Scene &scene, const View &view, SDL_Rect frame, int w, int h, bool palette) {
        const auto &light = *scene.lighting;
        int mx = int((1 - scene.scale) * frame.w / 4), my = int((1 - scene.scale) * frame.h / 2);
        int vw = frame.w - 2 * mx, vh = frame.h - 2 * my;
        gl.Viewport(frame.x + mx, frame.y + my, vw, vh);
        gl.Uniform4f(viewportScale, scene.scale * frame.w / vw, scene.scale * frame.h / vh, -3.f/vw, 2.f/vh);
        gl.Enable(GL_SCISSOR_TEST);
        gl.Scissor(frame.x + mx, frame.y + my, vw, vh);
        clear(palette ? damageColor(scene.ceiling) : scene.ceiling, GL_COLOR_BUFFER_BIT);
        gl.Scissor(frame.x + mx, frame.y + my, vw,
                   std::clamp(frame.h / 2 - my - scene.horizonOffset(view.horizon), 0, vh));
        clear(palette ? damageColor(scene.floor) : scene.floor, GL_COLOR_BUFFER_BIT);
        gl.Disable(GL_SCISSOR_TEST);
        gl.Uniform4f(camera, view.x, view.y, view.z, view.yaw);
        gl.Uniform2f(lens, .8f * 4.f / 3.f, 2.f * scene.horizonOffset(view.horizon) / (frame.h * scene.scale));
        SMUTARD_STAGE(geometry);
        const auto projection = smutard::Projection::from(scene,view,frame.w,frame.h);
        visible.project(projection, frame.w);
        for (size_t i = 0; i < batches.size(); ++i) {
            auto &b = batches[i];
            if (i >= scene.dynamicStart) {
                const auto &vertices = scene.materials[i].triangles;
                b.count = static_cast<GLsizei>(vertices.size());
                if (!b.count)
                    continue;
                if (vertices.front().horizontal < 0) {
                    drawWalls(scene, i, b, projection, frame, mx, my, {}, true);
                    continue;
                }
                SMUTARD_STAGE(submit);
                gl.BindBuffer(GL_ARRAY_BUFFER, b.buffer);
                gl.BufferData(GL_ARRAY_BUFFER, vertices.size() * sizeof(Vertex), vertices.data(),
                              GL_STREAM_DRAW);
                SMUTARD_STAGE(geometry);
            }
            if (!b.planes.empty()) {
                const auto &m=scene.materials[i];
                drawPlanes(scene,i,b,projection,frame,mx,my,m.scroll(scene.floors->surfaceFrame,!light.indexed),light);
            }
            if (!b.walls.empty()) {
                const auto &m=scene.materials[i];
                drawWalls(scene,i,b,projection,frame,mx,my,m.scroll(scene.floors->surfaceFrame,!light.indexed),false);
            }
            if (!b.count)
                continue;
            if (!scene.billboards.empty() && i>=scene.spriteStart) continue;
            SMUTARD_STAGE(submit);
            const auto offset = scene.materials[i].scroll(scene.floors->surfaceFrame, !scene.lighting->indexed);
            gl.Uniform2f(scroll, offset[0], offset[1]);
            gl.BindTexture(GL_TEXTURE_2D, b.texture);
            gl.BindBuffer(GL_ARRAY_BUFFER, b.buffer);
            attributes();
            gl.DrawArrays(GL_TRIANGLES, 0, b.count);
            SMUTARD_STAGE(geometry);
        }
        if (!scene.billboards.empty()) {
            SMUTARD_STAGE(sprites);
            gl.DepthFunc(GL_LEQUAL);
            gl.DepthMask(GL_FALSE);
            gl.Uniform2f(scroll,0,0);
            for (const auto &sprite : scene.billboards) {
                const auto r=sprite.raster(light.indexed);
                const auto &mat=scene.materials[sprite.material];
                const int end=std::min(frame.h-my-int(!light.indexed),r.y+r.h);
                if (end<=std::max(my,r.y) || r.x+r.w<=mx || r.x>=frame.w-mx) continue;
                spriteMask(scene,sprite,frame,mx,my);
                // Equal integer depths must stay equal for GL_LEQUAL. Reprojecting
                // the individual corners can reverse the order of overlapping poses.
                gl.Uniform1f(spriteDepth,sprite.depth);
                gl.Uniform4f(spriteRect,2.f*(r.x-mx)/vw-1,1-2.f*(r.y-my)/vh,
                             2.f*(r.x+r.w-mx)/vw-1,1-2.f*(end-my)/vh);
                gl.Uniform4f(spriteSample,frame.x+r.x,frame.y+frame.h-r.y,
                             sprite.stepX(mat.width)/65536.f,sprite.stepY(mat.height)/65536.f);
                gl.Uniform2f(spriteTexel,1.f/mat.width,1.f/mat.height);
                if (sprite.blend) {
                    const int x=std::max(0,r.x), y=std::max(0,r.y);
                    const int right=std::min(frame.w,r.x+r.w), bottom=std::min(frame.h,r.y+r.h);
                    if (right<=x || bottom<=y) continue;
                    gl.ActiveTexture(GL_TEXTURE3);
                    if (w!=copyWidth || h!=copyHeight) {
                        gl.TexImage2D(GL_TEXTURE_2D,0,GL_RGBA,w,h,0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
                        copyWidth=w;
                        copyHeight=h;
                    }
                    const int sx=frame.x+x, sy=frame.y+frame.h-bottom;
                    gl.CopyTexSubImage2D(GL_TEXTURE_2D,0,sx,sy,sx,sy,right-x,bottom-y);
                    gl.ActiveTexture(GL_TEXTURE0);
                }
                gl.Uniform2f(backdropSize,sprite.blend ? w : 0,h);
                const auto &b=batches[sprite.material];
                gl.BindTexture(GL_TEXTURE_2D,b.texture);
                gl.BindBuffer(GL_ARRAY_BUFFER,b.buffer);
                attributes();
                gl.DrawArrays(GL_TRIANGLES,GLint(sprite.first),6);
            }
            gl.Uniform2f(backdropSize,0,0);
            gl.DepthMask(GL_TRUE);
            gl.DepthFunc(GL_LESS);
        }
    }
    void draw(const Scene &scene, const View &view, const std::string &capture) override {
        int w, h;
        SDL_GL_GetDrawableSize(window, &w, &h);
        if (w <= 0 || h <= 0)
            return;
        gl.Viewport(0, 0, w, h);
        clear(0xff000000, GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        auto frame = gameViewport(w, h);
        const bool palette = scene.damageFlash && scene.lighting->indexed;
        const bool grid = scene.damageFlash && !scene.lighting->indexed;
        const auto &light = *scene.lighting;
        gl.Uniform4f(lightSettings, light.edge / light.cellSide, light.step / light.cellSide,
                     light.indexed ? 1.f : 0.f, palette ? 1.f : 0.f);
        if (!scene.opaqueOverlay) drawWorld(scene, view, frame, w, h, palette);
        SMUTARD_STAGE(overlay);
        if (grid || scene.fps || scene.overlay || scene.sight || !scene.hand.pixels.empty()) {
            gl.Disable(GL_DEPTH_TEST);
            gl.Uniform1i(overlayMode, 1);
            gl.BindBuffer(GL_ARRAY_BUFFER, overlayBuffer);
            attributes();
            auto drawLayer = [&](const smutard::Texture &layer, GLuint texture, unsigned revision,
                                 unsigned &uploaded, SDL_Rect rect) {
                gl.Viewport(rect.x, rect.y, rect.w, rect.h);
                gl.BindTexture(GL_TEXTURE_2D, texture);
                if (uploaded != revision) {
                    upload(layer.width, layer.height, layer.pixels);
                    uploaded = revision;
                }
                gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            };
            if (!scene.opaqueOverlay && !scene.hand.pixels.empty()) {
                const auto r = scene.handRect;
                drawLayer(scene.hand, handTexture, scene.handRevision, uploadedHand,
                          {frame.x + r.x, frame.y + frame.h - r.y - r.h, r.w, r.h});
            }
            if (scene.overlay) {
                gl.Uniform1i(overlayMode, 3);
                gl.Uniform2f(layerOrigin, float(frame.x), float(frame.y + frame.h));
                gl.Uniform4f(layerSize, scene.overlay->width, scene.overlay->height, frame.w, frame.h);
                drawLayer(*scene.overlay, overlayTexture, scene.overlayRevision, uploadedRevision, frame);
                gl.Uniform1i(overlayMode, 1);
            }
            if (scene.sight) {
                const auto r = scene.sightRect(frame.w, frame.h);
                drawLayer(*scene.sight, sightTexture, scene.sightRevision, uploadedSight,
                          {frame.x + r.x, frame.y + frame.h - r.y - r.h, r.w, r.h});
            }
            if (grid) {
                gl.Uniform1i(overlayMode, 2);
                gl.Uniform2f(layerOrigin, float(frame.x), float(frame.y + frame.h));
                gl.Viewport(frame.x, frame.y, frame.w, frame.h);
                gl.DrawArrays(GL_TRIANGLE_STRIP, 0, 4);
            }
            if (scene.fps) {
                gl.Uniform1i(overlayMode, 1);
                const auto &fps = *scene.fps;
                drawLayer(fps, fpsTexture, scene.fpsRevision, uploadedFps,
                          {frame.x + frame.w - fps.width - 4, frame.y + frame.h - fps.height - 4,
                           fps.width, fps.height});
            }
            gl.Uniform1i(overlayMode, 0);
            gl.Enable(GL_DEPTH_TEST);
        }
        if (!capture.empty() || captureRGB) {
            std::vector<Uint32> pixels(size_t(w) * h);
            gl.ReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
            for (auto &pixel : pixels) pixel |= SDL_SwapLE32(0xff000000u);
            for (int y = 0; y < h / 2; ++y)
                std::swap_ranges(pixels.begin() + y * w, pixels.begin() + (y + 1) * w,
                                 pixels.begin() + (h - y - 1) * w);
            auto *s =
                SDL_CreateRGBSurfaceWithFormatFrom(pixels.data(), w, h, 32, 4 * w, SDL_PIXELFORMAT_RGBA32);
            if (!s)
                throw std::runtime_error(SDL_GetError());
            int status = saveCapture(s, capture, captureRGB);
            SDL_FreeSurface(s);
            if (status < 0)
                throw std::runtime_error(SDL_GetError());
        }
        SMUTARD_STAGE(present);
        SDL_GL_SwapWindow(window);
    }
};
} // namespace
std::unique_ptr<Backend> opengl(SDL_Window *w, const Scene &s, bool es) {
    return std::make_unique<Hardware>(w, s, es);
}
