// Windows only, isolated offscreen OpenGL check. No Minecraft or Arke calls.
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
    ensure(argc==2,"Usage liquid-gpu ROOT");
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

    API(void,glUniform1f,GLint,GLfloat);
    API(void,glUniform1i,GLint,GLint);
    API(void,glUniformMatrix4fv,GLint,GLsizei,GLboolean,GLfloat const*);
    API(void,glDispatchCompute,GLuint,GLuint,GLuint);

    API(void,glBindImageTexture,GLuint,GLuint,GLint,GLboolean,GLint,GLenum,GLenum);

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

    auto pair=[&](char const* vs,char const* fs) {
        return program({compile(vs,0x8b31),compile(fs,0x8b30)});
    };
    auto draw=pair("ball.vsh","ball.fsh");
    auto resolve=pair("resolve.vsh","resolve.fsh");
    if(std::filesystem::exists(root/"composite.vsh")) {
        pair("composite.vsh","composite.fsh");
        pair("gbuffers_textured.vsh","gbuffers_textured.fsh");
        pair("gbuffers_textured_lit.vsh","gbuffers_textured_lit.fsh");
        std::cout<<"Three expanded Overworld programs linked\n";
    }
    constexpr int n=64;
    GLuint image{};
    glGenTextures(1,&image);
    glBindTexture(GL_TEXTURE_2D,image);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
    std::vector<int> raw(n*n);
    glTexImage2D(GL_TEXTURE_2D,0,0x8235,n,n,0,0x8d94,GL_INT,raw.data());
    glBindImageTexture(0,image,0,GL_FALSE,0,0x88ba,0x8235);
    glViewport(0,0,n,n);
    glUseProgram(draw);
    auto quad=[&](float z,bool marked){
        glBegin(GL_QUADS);
        glColor4ub(marked ? 106 : 107,177,219,64);
        for(int k=0;k<4;++k) {
            int x=(k==1 || k==2),y=k>=2;
            glTexCoord2f(float(498+x)/2048.f,float(1728+y)/2048.f);
            glVertex3f(x?1.f:-1.f,y?1.f:-1.f,-z);
        }
        glEnd();
        glMemoryBarrier(0xffffffffu);
    };
    quad(.4f,false);
    glGetTexImage(GL_TEXTURE_2D,0,0x8d94,GL_INT,raw.data());
    for(int x:raw) ensure(x==0,"ordinary particle contaminated depth");
    quad(.8f,true);quad(.6f,true);quad(.9f,true);
    glGetTexImage(GL_TEXTURE_2D,0,0x8d94,GL_INT,raw.data());
    ensure(!glGetError(),"image access");
    for(int y=0;y<n;++y) for(int x=0;x<n;++x) {
        float const u=float(2*x+1)/n-1,v=float(2*y+1)/n-1,d2=1-u*u-v*v;
        int const code=raw[y*n+x];
        if(d2<=0.f) ensure(!code,"outside silhouette");
        else {
            float r;
            memcpy(&r,&code,sizeof r);
            ensure(std::abs(1.f/r-(.6f-249.f/2048*std::sqrt(d2)))<.00001f,"front cap or depth order");
        }
    }
    glUseProgram(resolve);
    auto pixel=[&](int x,int y,float terrain,float other){
        glUniform1f(glGetUniformLocation(resolve,"terrain"),terrain);
        glUniform1f(glGetUniformLocation(resolve,"other"),other);
        quad(.8f,false);
        GLfloat rgba[4]{};
        glReadPixels(x,y,1,1,GL_RGBA,GL_FLOAT,rgba);
        ensure(!glGetError(),"surface readback");
        return std::vector<float>(rgba,rgba+4);
    };
    auto front=pixel(32,32,1,0);
    ensure(front[2]>.98f && std::abs(front[0]-.5f)<.03f && std::abs(front[1]-.5f)<.03f,"center normal");
    ensure(pixel(52,32,1,0)[0]>.55f && pixel(12,32,1,0)[0]<.45f,"one-sided normal reconstruction");
    ensure(pixel(32,32,.4f,0)[2]==0 && pixel(32,32,1,.4f)[2]==0,"foreground occlusion");
    ensure(pixel(0,0,1,0)[2]==0,"empty corner");
    std::cout<<"4096 spherical-depth comparisons, ordinary particle rejection, normals and occlusion passed\n";
    if(std::filesystem::exists(root/"vertical.csh")) {
        std::ifstream input(root/"start.bin",std::ios::binary);
        input.read(reinterpret_cast<char*>(raw.data()),n*n*4);
        ensure(input.good(),"test field");
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,n,n,0x8d94,GL_INT,raw.data());
        GLuint scratch{};
        glGenTextures(1,&scratch);
        glBindTexture(GL_TEXTURE_2D,scratch);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
        std::fill(raw.begin(),raw.end(),0);
        glTexImage2D(GL_TEXTURE_2D,0,0x8235,n,n,0,0x8d94,GL_INT,raw.data());
        glBindImageTexture(1,scratch,0,GL_FALSE,0,0x88ba,0x8235);
        float const camera[]={1,0,0,0,0,1.7f,0,0,0,0,1,0,0,0,0,1};
        for(auto file:{"vertical.csh","horizontal.csh"}) {
            auto pass=program({compile(file,0x91b9)});
            glUseProgram(pass);
            glUniform1i(glGetUniformLocation(pass,"fppLiquidDepth"),0);
            glUniform1i(glGetUniformLocation(pass,"fppLiquidTemp"),1);
            glUniformMatrix4fv(glGetUniformLocation(pass,"gbufferProjection"),1,GL_FALSE,camera);
            glDispatchCompute(n/16,n/16,1);
            glMemoryBarrier(0xffffffffu);
            ensure(!glGetError(),"filter dispatch");
        }
        glBindTexture(GL_TEXTURE_2D,image);
        glGetTexImage(GL_TEXTURE_2D,0,0x8d94,GL_INT,raw.data());
        ensure(!glGetError(),"filter readback");
        std::ofstream output(root/"filtered.bin",std::ios::binary);
        output.write(reinterpret_cast<char*>(raw.data()),n*n*4);
        ensure(output.good(),"filtered field");
    }
    return 0;
} catch(std::exception const& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
