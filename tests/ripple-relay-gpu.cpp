// Windows only, isolated offscreen OpenGL check. No Minecraft or Arke calls.
#include "RippleRelay.h"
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
using namespace physics_pro::ripple;
static void ensure(bool condition,char const* message) {
    if(!condition) throw std::runtime_error(message);
}
struct Context {
    HWND window=CreateWindowExW(0,L"STATIC",L"",WS_POPUP,0,0,1,1,nullptr,nullptr,GetModuleHandle(nullptr),nullptr);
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
    ensure(argc==2,"Usage ripple-relay-gpu ROOT");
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
    API(int,glGetUniformLocation,GLuint,char const*);
    API(void,glUniform1i,GLint,GLint);
    API(void,glUniform1f,GLint,GLfloat);
    API(void,glUniform3f,GLint,GLfloat,GLfloat,GLfloat);
    API(void,glBindImageTexture,GLuint,GLuint,GLint,GLboolean,GLint,GLenum,GLenum);
    API(void,glDispatchCompute,GLuint,GLuint,GLuint);
    API(void,glMemoryBarrier,GLbitfield);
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
    auto draw=program({compile("water.vsh",0x8b31),compile("water.fsh",0x8b30)});
    GLuint passes[7]{};
    for(int i=0;i<7;++i) {
        auto file="step"+std::to_string(5+i)+".csh";
        passes[i]=program({compile(file.c_str(),0x91b9)});
    }
    int constexpr n=256;
    GLuint tex[6]{};
    GLenum const formats[]={0x8814,0x8814,0x8814,0x8235,0x822f,0x822f};
    int const widths[]={1024,1024,4,n,n,n},heights[]={3,1,3,3*n,3*n,3*n};
    char const* bindings[]={"fppRippleInbox","fppRippleSeen","fppRippleMeta","fppRippleForce","fppRippleA","fppRippleB"};
    std::vector<float> pixels(12*n*n,0.f);
    std::vector<int> zeros(3*n*n,0);
    glGenTextures(6,tex);
    for(int i=0;i<6;++i) {
        glBindTexture(GL_TEXTURE_2D,tex[i]);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        if(i==3) glTexImage2D(GL_TEXTURE_2D,0,formats[i],n,3*n,0,0x8d94,GL_INT,zeros.data());
        else glTexImage2D(GL_TEXTURE_2D,0,formats[i],widths[i],heights[i],0,GL_RGBA,GL_FLOAT,pixels.data());
        glBindImageTexture(i,tex[i],0,GL_FALSE,0,0x88ba,formats[i]);
    }
    ensure(!glGetError(),"texture setup");
    int const layers[]={0,62,69,80,63};
    // Cross bit 31, word and 128-lane boundaries. Use slot 1023 for the
    // incomplete packet and its eventual replacement in the second bank.
    unsigned const slots[]={31,32,127,128,511};
    Camera eye{0,64,0};
    auto send=[&](int i,int frame,bool incomplete) {
        auto e=explosion({double(6*i-14),double(layers[i]),-2.},true).value();
        auto packet=encodeRelay(e,layers[i],12+frame+(i==4),slots[i],eye).value();
        glUseProgram(draw);
        glUniform1i(glGetUniformLocation(draw,"frameCounter"),frame);
        glUniform1i(glGetUniformLocation(draw,"fppRippleInbox"),0);
        glBegin(GL_POINTS);
        for(int part=0;part<(incomplete?2:3);++part) {
            auto m=packet.parts[part];
            glColor4f(m.r,m.g,m.b,m.a);
            glTexCoord2f(m.u/2048.f,m.v/2048.f);
            glVertex3f(0,0,0);
        }
        glEnd();
    };
    for(int frame=0;frame<3;++frame) {
        glBindTexture(GL_TEXTURE_2D,tex[3]);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,n,3*n,0x8d94,GL_INT,zeros.data());
        glBindTexture(GL_TEXTURE_2D,tex[0]);
        if(frame==0) {
            for(int i=0;i<4;++i) send(i,frame,false);
            send(4,frame,true);
        }
        if(frame==2) send(4,frame,false);
        glMemoryBarrier(0xffffffff);
        ensure(!glGetError(),"marker dispatch");
        for(int i=0;i<7;++i) {
            GLuint p=passes[i];
            glUseProgram(p);
            glUniform1i(glGetUniformLocation(p,"frameCounter"),frame);
            glUniform1f(glGetUniformLocation(p,"frameTime"),1.f/60.f);
            glUniform3f(glGetUniformLocation(p,"cameraPosition"),0,64,0);
            glUniform1i(glGetUniformLocation(p,"fppRippleEvents"),0);
            for(int k=0;k<6;++k) glUniform1i(glGetUniformLocation(p,bindings[k]),k);
            if(i==0) glDispatchCompute(1,1,1);
            else if(i==1) glDispatchCompute(1024,1,1);
            else glDispatchCompute(n/16,n*3/16,1);
            glMemoryBarrier(0xffffffff);
            ensure(!glGetError(),"compute dispatch");
        }
        glBindTexture(GL_TEXTURE_2D,tex[2]);
        float stats[48]{};
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,stats);
        bool found[5]{};
        LayerSet serial;
        for(int i=0;i<(frame==2?5:4);++i) serial.consider(layers[i],eye.y);
        for(int row=0;row<3;++row) {
            int const y=int(stats[16*row+12]);
            ensure(y==serial.levels[row],"Parallel packet scheduler changed row order");
            int id=0;
            while(id<5 && layers[id]!=y) ++id;
            ensure(id>=1 && id<5 && !found[id],"Unrecognized layer");
            found[id]=true;
            bool fresh=frame==0 || id==4;
            ensure(stats[row*16+2]==(fresh?479.f:479.f-frame),"Incomplete/repeated packet or stale layer");
            glBindTexture(GL_TEXTURE_2D,tex[4+int(stats[16*row])]);
            glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,pixels.data());
            ensure(!glGetError(),"history readback");
            if(!fresh) continue;
            auto reference=explosion({double(6*id-14),double(y),-2},true).value();
            float peak=0.f;
            for(int v=0;v<n;++v) for(int u=0;u<n;++u) {
                float dx=(u+.5f)*.25f-32.f-float(reference.x);
                float dz=(v+.5f)*.25f-32.f-float(reference.z);
                float d=std::sqrt(dx*dx+dz*dz)/10.f;
                float const expected=profile(reference,d)*1.35f;
                float const value=pixels[4*((row*n+v)*n+u)];
                ensure(std::isfinite(value),"nonfinite height");
                peak=std::max(peak,std::abs(expected-value));
            }
            ensure(peak<.0011f,"Explosion grid mismatch");
        }
        ensure(found[1] && found[2] && found[frame==2?4:3],"Layer selection mismatch");
    }
    std::cout<<"Real GLSL marker, three fields, explosion heights, partial packet rejection, dedup and eviction passed\n";
    return 0;
} catch(std::exception const& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
