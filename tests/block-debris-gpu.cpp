// Windows only, isolated offscreen OpenGL check. No Minecraft or Arke calls.
#include "BlockDebrisTriangles.h"
#include <vector>
#include <cmath>
#include <Windows.h>
#include <gl/GL.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")

static void ensure(bool condition,char const* message) {
    if(!condition) throw std::runtime_error(message);
}
struct Context {
    HWND window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,64,64,nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
    HDC dc=window ? GetDC(window) : nullptr;
    HGLRC context=nullptr;
    Context() {
        ensure(dc!=nullptr,"Offscreen WGL unavailable");
        PIXELFORMATDESCRIPTOR format{};
        format.nSize=sizeof(format);
        format.nVersion=1;
        format.dwFlags=PFD_DRAW_TO_WINDOW|PFD_SUPPORT_OPENGL;
        format.iPixelType=PFD_TYPE_RGBA;
        format.cColorBits=32;
        int index=ChoosePixelFormat(dc,&format);
        ensure(index && SetPixelFormat(dc,index,&format),"pixel format");
        context=wglCreateContext(dc);
        ensure(context && wglMakeCurrent(dc,context),"WGL context");
        std::cout<<glGetString(GL_VERSION)<<" "<<glGetString(GL_RENDERER)<<'\n';
    }
    ~Context() {
        wglMakeCurrent(nullptr,nullptr);
        wglDeleteContext(context);
        ReleaseDC(window,dc);
        DestroyWindow(window);
    }
};
#define API(ret,name,...) auto name=reinterpret_cast<ret (APIENTRY *)(__VA_ARGS__)>(wglGetProcAddress(#name));ensure(name!=nullptr,#name)
static std::string read(std::filesystem::path const& dir,char const* file) {
    std::ifstream input(dir/file,std::ios::binary);
    ensure(input.good(),file);
    std::ostringstream text;
    text<<input.rdbuf();
    return text.str();
}
int main(int argc,char** argv) try {
    ensure(argc==2,"Usage block-debris-gpu ROOT");
    std::filesystem::path root=argv[1];
    Context context;
#pragma warning(push)
#pragma warning(disable:4191)
    API(GLuint,glCreateShader,GLenum);
    API(void,glShaderSource,GLuint,GLsizei,char const* const*,GLint const*);
    API(void,glCompileShader,GLuint);
    API(void,glGetShaderiv,GLuint,GLenum,GLint*);
    API(void,glGetShaderInfoLog,GLuint,GLsizei,GLsizei*,char*);
    API(GLuint,glCreateProgram);
    API(void,glAttachShader,GLuint,GLuint);
    API(void,glLinkProgram,GLuint);
    API(void,glGetProgramiv,GLuint,GLenum,GLint*);
    API(void,glGetProgramInfoLog,GLuint,GLsizei,GLsizei*,char*);
    API(void,glUseProgram,GLuint);
#pragma warning(pop)
    auto compile=[&](char const* file,GLenum type) {
        auto src=read(root,file);
        auto shader=glCreateShader(type);
        char const* source=src.c_str();
        glShaderSource(shader,1,&source,nullptr);
        glCompileShader(shader);
        int ok=0;
        glGetShaderiv(shader,0x8b81,&ok);
        if(!ok) {
            char message[4096]{};
            glGetShaderInfoLog(shader,sizeof(message),nullptr,message);
            std::cerr<<file<<" "<<message<<"\n";
            throw std::runtime_error("GLSL compile failed");
        }
        return shader;
    };
    auto program=[&](std::initializer_list<GLuint> shaders) {
        auto p=glCreateProgram();
        for(auto s:shaders) glAttachShader(p,s);
        glLinkProgram(p);
        int ok=0;
        glGetProgramiv(p,0x8b82,&ok);
        if(!ok) {
            char message[4096]{};
            glGetProgramInfoLog(p,sizeof(message),nullptr,message);
            std::cerr<<message<<"\n";
            throw std::runtime_error("GLSL link failed");
        }
        return p;
    };

    auto pair=[&](char const* vs,char const* fs) {
        return program({compile(vs,0x8b31),compile(fs,0x8b30)});
    };

    pair("gbuffers_textured.vsh","gbuffers_textured.fsh");
    pair("gbuffers_textured_lit.vsh","gbuffers_textured_lit.fsh");
    std::cout<<"Both expanded Overworld particle pairs linked\n";
    glUseProgram(pair("debris.vsh","debris.fsh"));
    using namespace physics_pro::debris;
    particles::Sprite s{};
    ensure(particles::triangles::encode({.2,.375},{.21,.369},{.19,.389},s),"invalid tag");
    glViewport(0,0,64,64);
    glDisable(GL_DITHER);
    glClearColor(0,0,0,0);
    for(int sample=0;sample<4;++sample) {
        bool tagged=sample>=2;
        auto vertex=[&](bool x,bool y) {
            glTexCoord2f(tagged?float(x?s.hi.u:s.lo.u):float(x),
                         tagged?float(y?s.hi.v:s.lo.v):float(y));
            glVertex2f(x?1.f:-1.f,y?1.f:-1.f);
        };
        glClear(GL_COLOR_BUFFER_BIT);
        glBegin(GL_QUADS);
        if(sample&1) vertex(false,true);
        vertex(false,false);vertex(true,false);vertex(true,true);
        if(!(sample&1)) vertex(false,true);
        glEnd();
        GLubyte pixels[64][64][4]{};
        glReadPixels(0,0,64,64,GL_RGBA,GL_UNSIGNED_BYTE,pixels);
        ensure(glGetError()==GL_NO_ERROR,"GL readback error");
        unsigned count=0;
        for(int i=0;i<64;++i) for(int j=0;j<64;++j) {
            auto pixel=pixels[j][i];
            bool visible=pixel[2]>0;
            ensure(visible==(!tagged || i+j<=63),"triangle mask");
            if(!visible) continue;
            ++count;
            double x=(i+.5)/64,y=(j+.5)/64;
            double u=tagged?.2+.01*x-.01*y:x,v=tagged?.375-.006*x+.014*y:y;
            ensure(std::abs(pixel[0]/255.-u)<.005 && std::abs(pixel[1]/255.-v)<.005,"UV mismatch");
        }
        std::cout<<(tagged?"Clipped":"Vanilla")<<" diagonal "<<(sample&1)<<" "<<count<<"/4096 pixels\n";
    }
    return 0;
} catch(std::exception const& e) {
    std::cerr<<e.what()<<'\n';
    return 1;
}
