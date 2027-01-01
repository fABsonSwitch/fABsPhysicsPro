// Windows only, isolated offscreen OpenGL check. No Minecraft or Arke calls.
#include "FftOcean.h"
#include <Windows.h>
#include <gl/GL.h>
#include <filesystem>
#include <bit>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>
#pragma comment(lib,"opengl32.lib")
#pragma comment(lib,"user32.lib")
#pragma comment(lib,"gdi32.lib")
using namespace physics_pro::fft;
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
#include "fft-vertex.h"
static std::string read(std::filesystem::path const& dir,char const* file) {
    std::ifstream input(dir/file,std::ios::binary);
    ensure(input.good(),file);
    std::ostringstream text;
    text<<input.rdbuf();
    return text.str();
}
int main(int argc,char** argv) try {
    ensure(argc==4 || argc==5,"Usage fft-gpu ROOT SIDE HEADING [WATER_MATERIAL|--timing]");
    bool const timing=argc==5 && std::string(argv[4])=="--timing";
    std::filesystem::path root=argv[1];
    Settings cfg;
    int const n=cfg.resolution=std::stoi(argv[2]);
    cfg.heading(std::stof(argv[3]));
    Ocean ref(cfg);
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
    API(void,glActiveTexture,GLenum);
    API(int,glGetUniformLocation,GLuint,char const*);
    API(void,glUniform1i,GLint,GLint);
    API(void,glUniform1f,GLint,GLfloat);
    API(void,glGenFramebuffers,GLsizei,GLuint*);
    API(void,glBindFramebuffer,GLenum,GLuint);
    API(void,glFramebufferTexture2D,GLenum,GLenum,GLenum,GLuint,GLint);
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
    bool const tuned=read(root,"clock.fsh").find("#define FPP_TUNABLE")!=std::string::npos;
    int const widthClock=tuned?4:2;
    float fallbackClock[16]{};
    auto clockShader=program({compile("clock.vsh",0x8b31),compile("clock.fsh",0x8b30)});
    program({compile("water.vsh",0x8b31),compile("water.fsh",0x8b30)});
    {
        GLuint framebuffer{},history[2]{};
        glGenFramebuffers(1,&framebuffer);
        glBindFramebuffer(0x8d40,framebuffer);
        glGenTextures(2,history);
        float values[16]{};
        for(auto tex:history) {
            glBindTexture(GL_TEXTURE_2D,tex);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D,0,0x8814,widthClock,1,0,GL_RGBA,GL_FLOAT,values);
        }
        glViewport(0,0,widthClock,1);
        glUseProgram(clockShader);
        glUniform1i(glGetUniformLocation(clockShader,"colortex22"),0);
        glUniform1f(glGetUniformLocation(clockShader,"frameTime"),.01f);
        auto const windLocation=glGetUniformLocation(clockShader,"fppWindHeading");
        if(windLocation>=0) {
            GLuint signal{};
            glGenTextures(1,&signal);
            glActiveTexture(0x84c1);
            glBindTexture(GL_TEXTURE_2D,signal);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glUniform1i(windLocation,1);
            glActiveTexture(0x84c0);
        }
        Clock clock;
        int previous=-1;
        for(int frame=0;frame<160;++frame) {
            int const now=frame<2?0:frame<100?(23997+frame/2)%24000:6000+frame/2;
            float const rain=frame>18?.6f:0.f,thunder=frame>30?.4f:0.f;
            bool const suspended=windLocation>=0 && frame>=40 && frame<60 && frame!=50;
            int elapsed=(now-previous+24000)%24000;
            if(elapsed>20) elapsed=1;
            if(frame==0 || frame==2) {
                clock={};
                clock.seconds=now*.0385;
            } else if(elapsed && !suspended) clock.advance(.05,tuned ? .12f+1.25f*rain+.5f*thunder : .75f*rain+.25f*thunder,tuned ? 1.75f : 1.f);
            previous=now;
            if(windLocation>=0) {
                // Include immediate resume, stale pause and a frame-counter reset.
                float const age=frame==60 ? 241.f : frame==61 ? -1.f : 0.f;
                float const mode=suspended || age!=0.f ? -1.f : 1.f;
                float const packet[]={0,0,0,0,mode<0 ? 0.f : float(clock.seconds),400.f-age,mode,732.f,
                    1.25f,1.75f,.55f,751.f,.8f,.65f,0.f,752.f,.12f,1.25f,.5f,753.f};
                glUniform1i(glGetUniformLocation(clockShader,"frameCounter"),400);
                glActiveTexture(0x84c1);
                glTexImage2D(GL_TEXTURE_2D,0,0x8814,5,1,0,GL_RGBA,GL_FLOAT,packet);
                glActiveTexture(0x84c0);
            }
            glUniform1i(glGetUniformLocation(clockShader,"worldTime"),now);
            glUniform1f(glGetUniformLocation(clockShader,"rainStrength"),rain);
            glUniform1f(glGetUniformLocation(clockShader,"thunderStrength"),rain*thunder);
            glBindTexture(GL_TEXTURE_2D,history[frame&1]);
            glFramebufferTexture2D(0x8d40,0x8ce0,GL_TEXTURE_2D,history[1-(frame&1)],0);
            glRectf(-1,-1,1,1);
            glReadPixels(0,0,widthClock,1,GL_RGBA,GL_FLOAT,values);
            if(tuned && frame==0) {
                std::cout<<"Clock relay";
                for(float f:values) std::cout<<" "<<f;
                std::cout<<"\n";
            }
            if(tuned) ensure(values[8]==1.25f && values[9]==1.75f && values[10]==.55f &&
                values[11]==751.f && values[12]==.8f && values[13]==.65f && values[15]==752.f,"Ocean controls");
            ensure(glGetError()==0,"Clock FBO");
            ensure(values[3]==(suspended ? 620.f : 619.f) && int(values[4])==now &&
               std::abs(clock.seconds-values[0])<.0001 && std::abs(clock.speed-values[1])<.00001f &&
               std::abs(clock.scale-values[2])<.00001f,"Clock drift");
        }
        if(tuned) {
            // Drop each subset of the three particle markers. The same
            // resulting clock drives the real first FFT dispatch below.
            for(int mask=0;mask<8;++mask) {
                float const packet[]={0,0,0,0, 0,0,0,0, 0,0,1.5f,mask&1?751.f:0.f,
                                      0,0,0,mask&2?752.f:0.f, .9f,.1f,.2f,mask&4?753.f:0.f};
                glActiveTexture(0x84c1);
                glTexImage2D(GL_TEXTURE_2D,0,0x8814,5,1,0,GL_RGBA,GL_FLOAT,packet);
                glActiveTexture(0x84c0);
                glBindTexture(GL_TEXTURE_2D,history[0]);
                float const empty[16]{};
                glTexSubImage2D(GL_TEXTURE_2D,0,0,0,4,1,GL_RGBA,GL_FLOAT,empty);
                glFramebufferTexture2D(0x8d40,0x8ce0,GL_TEXTURE_2D,history[1],0);
                glUniform1i(glGetUniformLocation(clockShader,"worldTime"),0);
                glUniform1f(glGetUniformLocation(clockShader,"frameTime"),0.f);
                glRectf(-1,-1,1,1);
                glReadPixels(0,0,4,1,GL_RGBA,GL_FLOAT,values);
                ensure(glGetError()==0 && values[0]==0 && values[3]==619 && values[14]==0,
                       "Missing particles or stale normal fallback");
                if(mask==7) {
                    ensure(values[8]==0 && values[9]==0 && values[10]==1.5f &&
                           values[12]==0 && values[13]==0,"Zero controls lost");
                } else {
                    ensure(values[8]==1 && values[9]==1 && values[10]==1 && values[11]==751 &&
                           values[12]==.8f && values[13]==.5f && values[15]==752,"Mixed controls");
                    if(mask==0) std::copy_n(values,16,fallbackClock);
                }
            }
            // Frozen daylight still permits simulation. Check 20 Hz integration
            // and the intervening 80 Hz frames, including an explicit pause.
            Clock frozen;
            glUniform1f(glGetUniformLocation(clockShader,"frameTime"),.0125f);
            glUniform1f(glGetUniformLocation(clockShader,"rainStrength"),0.f);
            for(int i=0;i<128;++i) {
                bool const paused=i>=40 && i<56;
                float const speed=i>=112 ? 0.f : 1.f;
                float const packet[]={0,0,0,0, 0,400,-1.f,paused?732.f:0.f,
                                      1,speed,1,751, .8f,.5f,0,752, 0,.75f,.25f,753};
                glActiveTexture(0x84c1);
                glTexImage2D(GL_TEXTURE_2D,0,0x8814,5,1,0,GL_RGBA,GL_FLOAT,packet);
                glActiveTexture(0x84c0);
                glBindTexture(GL_TEXTURE_2D,history[i&1]);
                glFramebufferTexture2D(0x8d40,0x8ce0,GL_TEXTURE_2D,history[1-(i&1)],0);
                glRectf(-1,-1,1,1);
                glReadPixels(0,0,4,1,GL_RGBA,GL_FLOAT,values);
                if(!paused && i%4==3) frozen.advance(.05,0.f,speed);
                float const sub=paused ? 0.f : ((i+1)%4)*.0125f;
                ensure(values[3]==(paused ? 620.f : 619.f) &&
                       std::abs(values[0]-frozen.seconds)<.0001 && std::abs(values[6]-sub)<.00001f,
                       "Frozen daylight tick, pause, zero speed or interpolation");
            }
            std::cout<<"Frozen daylight, interpolation, pause and zero speed passed\n";
            if(read(root,"clock.fsh").find("resetHistory=t.y")!=std::string::npos) {
                // Deliberately vary wall time and daylight, then freeze and rewind.
                float const phases[]={1.f,1.015625f,1.015625f,.125f,.140625f};
                float const historyMode[]={2,1,3,2,1};
                for(int i=0;i<5;++i) {
                    float const packet[]={0,0,0,0, phases[i],400,float(2+i%2),732,
                                         1,1,1,751, .8f,.5f,0,752, 0,.75f,.25f,753};
                    glActiveTexture(0x84c1);
                    glTexImage2D(GL_TEXTURE_2D,0,0x8814,5,1,0,GL_RGBA,GL_FLOAT,packet);
                    glActiveTexture(0x84c0);
                    glBindTexture(GL_TEXTURE_2D,history[i&1]);
                    glFramebufferTexture2D(0x8d40,0x8ce0,GL_TEXTURE_2D,history[1-(i&1)],0);
                    glUniform1i(glGetUniformLocation(clockShader,"worldTime"),i*1100);
                    glUniform1f(glGetUniformLocation(clockShader,"frameTime"),.124f*i);
                    glRectf(-1,-1,1,1);
                    glReadPixels(0,0,4,1,GL_RGBA,GL_FLOAT,values);
                    ensure(glGetError()==0 && values[0]==phases[i] && values[3]==619 &&
                           values[5]==historyMode[i] && values[6]==0 && (values[7]>0)==bool(i%2),
                           "Replay phase, freeze, rewind or foam preference");
                }
                std::cout<<"Playback sub-tick, paused foam and history reset passed\n";
            }
        }
        glBindFramebuffer(0x8d40,0);
    }
    GLuint programs[5]{};
    char const* names[]={"rows.csh","columns.csh","surface.csh","mip-a.csh","mip-b.csh"};
    for(int i=0;i<5;++i) programs[i]=program({compile(names[i],0x91b9)});
    GLuint texture[5]{};
    GLenum const format[]{0x8814,0x8230,0x881a,0x881a,0x8814};
    char const* images[]={"fppFftXZ","fppFftY","fppFftPosition","fppFftSurface"};
    glGenTextures(5,texture);
    int const stride=n+2;
    std::vector<float> atlas(16*stride*stride);
    for(int i=0;i<5;++i) {
        int width=i<2?n:i<4?stride:widthClock, height=i<2?4*n:i<4?4*stride:1;
        glBindTexture(GL_TEXTURE_2D,texture[i]);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
        glTexImage2D(GL_TEXTURE_2D,0,format[i],width,height,0,GL_RGBA,GL_FLOAT,atlas.data());
        if(i<4) glBindImageTexture(i,texture[i],0,GL_FALSE,0,0x88ba,format[i]);
    }
    ensure(glGetError()==0,"Texture allocation");
    GLuint pyramid{};
    int const levels=std::bit_width(unsigned(n))-1;
    int const pitch=n/2+2,span=n-1+2*levels;
    glGenTextures(1,&pyramid);
    glBindTexture(GL_TEXTURE_2D,pyramid);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D,0,0x881a,pitch,4*span,0,GL_RGBA,GL_FLOAT,nullptr);
    glBindImageTexture(4,pyramid,0,GL_FALSE,0,0x88ba,0x881a);
    glBindTexture(GL_TEXTURE_2D,texture[4]);
    GLuint direction{};
    glGenTextures(1,&direction);
    glActiveTexture(0x84c1);
    glBindTexture(GL_TEXTURE_2D,direction);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
    float const signal[]={std::stof(argv[3]),0.f,0.f,731.f};
    glTexImage2D(GL_TEXTURE_2D,0,0x8814,1,1,0,GL_RGBA,GL_FLOAT,signal);
    glActiveTexture(0x84c0);
    int frame=0;
    for(float seconds:{0.f,1.75f,43.25f,900.f}) {
        ensure(ref.update(seconds),"reference");
        float const state[]={seconds,1.f,2.5f,619.f,0,0,0,437.f,1,1,1,751,.8f,.5f,0,752};
        glBindTexture(GL_TEXTURE_2D,texture[4]);
        glTexSubImage2D(GL_TEXTURE_2D,0,0,0,widthClock,1,GL_RGBA,GL_FLOAT,
                        tuned && frame==0 ? fallbackClock : state);
        for(int k=0;k<5;++k) {
            auto p=programs[k];
            glUseProgram(p);
            for(int i=0;i<4;++i) glUniform1i(glGetUniformLocation(p,images[i]),i);
            glUniform1i(glGetUniformLocation(p,"frameCounter"),frame);
            glUniform1i(glGetUniformLocation(p,"colortex22"),0);
            glUniform1i(glGetUniformLocation(p,"fppWindHeading"),1);
            glUniform1i(glGetUniformLocation(p,"fppFftPyramid"),4);
            if(k==4) glDispatchCompute(1,4,1);
            else if(k<2) glDispatchCompute(n*4,1,1);
            else glDispatchCompute(n/16,n/4,1);
            glMemoryBarrier(0xffffffff);
            ensure(glGetError()==0,"Compute dispatch");
        }
        if(argc==5 && !timing && frame==0)
            captureWater(compile("water.vsh",0x8b31),std::stof(argv[4]),texture[4],texture[2]);
        ++frame;
        std::cout<<n<<" side, "<<seconds<<" s";
        for(int type:{2,3}) {
            glBindTexture(GL_TEXTURE_2D,texture[type]);
            glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,atlas.data());
            ensure(glGetError()==0,"GPU readback");
            double total=0;
            float peak=0;
            for(int l=0;l<4;++l) {
                auto grid=type==2 ? ref.positions(l) : ref.normalAndFoam(l);
                for(int z=0;z<stride;++z) for(int x=0;x<stride;++x) {
                    int i=((l*stride+z)*stride+x)*4;
                    int index=((z+n-1)%n)*n+((x+n-1)%n);
                    int j=((l*stride+index/n+1)*stride+index%n+1)*4;
                    V refValue=grid[index];
                    float target[]={refValue.x,refValue.y,refValue.z};
                    for(int c=0;c<3;++c) {
                        ensure(std::isfinite(atlas[i+c]) && atlas[i+c]==atlas[j+c],"Nonfinite result or atlas seam");
                        float e=std::abs(atlas[i+c]-target[c]);
                        total+=e*e;
                        peak=std::max(peak,e);
                    }
                }
            }
            double rms=std::sqrt(total/(12.*stride*stride));
            std::cout<<(type==2 ? " XYZ " : " normal/foam ")<<rms<<" RMS "<<peak<<" peak";
            ensure(rms<(type==2?.001:.004),"GPU mismatch");
        }
        std::vector<float> mips(16*pitch*span);
        glBindTexture(GL_TEXTURE_2D,pyramid);
        glGetTexImage(GL_TEXTURE_2D,0,GL_RGBA,GL_FLOAT,mips.data());
        ensure(!glGetError(),"Mip readback");
        double peakMip=0;
        for (int layer=0;layer<4;++layer) {
            int base=layer*span;
            for(int size=n/2;size>=1;size/=2) {
                int scale=n/size;
                for(int z=-1;z<=size;++z) for(int x=-1;x<=size;++x) {
                    int i=((base+z+1)*pitch+x+1)*4;
                    int u=(x+size)%size,v=(z+size)%size;
                    int j=((base+v+1)*pitch+u+1)*4;
                    ensure(mips[i+3]==1.f,"Untouched mip pixel");
                    for(int c=0;c<3;++c) {
                        ensure(mips[i+c]==mips[j+c],"Mip border mismatch");
                        double mean=0;
                        for(int y=0;y<scale;++y) for(int a=0;a<scale;++a)
                            mean+=atlas[4*((layer*stride+1+v*scale+y)*stride+1+u*scale+a)+c];
                        peakMip=std::max(peakMip,std::abs(mips[i+c]-mean/(scale*scale)));
                    }
                }
                base+=size+2;
            }
        }
        ensure(peakMip<.001,"Mip average mismatch");
        std::cout<<" mip peak "<<peakMip<<"\n";
    }
    if(timing) {
        // Only time the ocean compute passes. Exclude readbacks, CPU reference,
        // texture allocation and shader compilation from the measured interval.
#pragma warning(push)
#pragma warning(disable:4191)
        API(void,glGenQueries,GLsizei,GLuint*);
        API(void,glBeginQuery,GLenum,GLuint);
        API(void,glEndQuery,GLenum);
        API(void,glGetQueryObjectui64v,GLuint,GLenum,std::uint64_t*);
        API(void,glDeleteQueries,GLsizei,GLuint const*);
#pragma warning(pop)
        GLuint query{};
        glGenQueries(1,&query);
        // Readback left the mip atlas on unit zero. Restore the active wave clock.
        glActiveTexture(0x84c0);
        glBindTexture(GL_TEXTURE_2D,texture[4]);
        constexpr GLenum elapsed=0x88bf, result=0x8866;
        constexpr int batch=64;
        for(int pass=0;pass<=5;++pass) {
            std::vector<double> samples;
            for(int round=0;round<15;++round) {
                glBeginQuery(elapsed,query);
                for(int j=0;j<batch;++j) {
                    for(int k=0;k<5;++k) {
                        if(pass!=5 && k!=pass) continue;
                        glUseProgram(programs[k]);
                        if(k==4) glDispatchCompute(1,4,1);
                        else if(k<2) glDispatchCompute(n*4,1,1);
                        else glDispatchCompute(n/16,n/4,1);
                        glMemoryBarrier(0xffffffff);
                    }
                }
                glEndQuery(elapsed);
                std::uint64_t ns{};
                glGetQueryObjectui64v(query,result,&ns);
                ensure(glGetError()==0 && ns,"GPU timer");
                if(round>=4) samples.push_back(double(ns)/(1000.*batch));
            }
            std::sort(samples.begin(),samples.end());
            std::cout<<"GPU us "<<(pass==5?"all":names[pass])<<" median "<<samples[samples.size()/2]
                     <<" range "<<samples.front()<<".."<<samples.back()<<"\n";
        }
        if(std::filesystem::exists(root/"fpp-fft-foam.r8")) {
            // Compare the standalone normal and foam material across resolutions.
            auto lookup=[&](char const* path,int width,int height) {
                auto bytes=read(root,path);
                ensure(bytes.size()==size_t(width)*height,"R8 size");
                GLuint tex{};
                glGenTextures(1,&tex);
                glBindTexture(GL_TEXTURE_2D,tex);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
                glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
                glPixelStorei(GL_UNPACK_ALIGNMENT,1);
                glTexImage2D(GL_TEXTURE_2D,0,0x8229,width,height,0,GL_RED,GL_UNSIGNED_BYTE,bytes.data());
                return tex;
            };
            GLuint framebuffer{},target{};
            glGenFramebuffers(1,&framebuffer);
            glBindFramebuffer(0x8d40,framebuffer);
            glGenTextures(1,&target);
            glActiveTexture(0x84c6);
            GLuint inputs[]={texture[4],texture[3],pyramid,lookup("fpp-fft-foam.r8",2048,2048),
                             lookup("fpp-foam-levels.r8",1026,2069)};
            char const* samplers[]={"colortex22","fppFftNormals","fppFftMip","fppFftFoam","fppFoamLevels"};
            auto draw=program({compile("screen.vsh",0x8b31),compile("water.fsh",0x8b30)});
            glUseProgram(draw);
            for(int i=0;i<5;++i) {
                glActiveTexture(0x84c0+i);
                glBindTexture(GL_TEXTURE_2D,inputs[i]);
                glUniform1i(glGetUniformLocation(draw,samplers[i]),i);
            }
            glActiveTexture(0x84c6);
            glBindTexture(GL_TEXTURE_2D,target);
            for(int width:{1718,1920,3440}) {
                int height=width==1718?664:width==1920?1080:1440;
                glTexImage2D(GL_TEXTURE_2D,0,0x881a,width,height,0,GL_RGBA,GL_FLOAT,nullptr);
                glFramebufferTexture2D(0x8d40,0x8ce0,GL_TEXTURE_2D,target,0);
                glViewport(0,0,width,height);
                std::vector<double> samples;
                for(int round=0;round<15;++round) {
                    glBeginQuery(elapsed,query);
                    for(int j=0;j<8;++j) glRectf(-1,-1,1,1);
                    glEndQuery(elapsed);
                    std::uint64_t ns{};
                    glGetQueryObjectui64v(query,result,&ns);
                    ensure(glGetError()==0 && ns,"Material timer");
                    if(round>=4) samples.push_back(double(ns)/8000.);
                }
                std::sort(samples.begin(),samples.end());
                std::cout<<"Material us "<<width<<"x"<<height<<" median "<<samples[samples.size()/2]
                         <<" range "<<samples.front()<<".."<<samples.back()<<"\n";
                std::vector<unsigned short> px(size_t(width)*height*4);
                glReadPixels(0,0,width,height,GL_RGBA,0x140b,px.data());
                ensure(glGetError()==0,"Material readback");
                std::ofstream file(root/(std::to_string(width)+".rgba16f"),std::ios::binary);
                file.write(reinterpret_cast<char const*>(px.data()),px.size()*2);
                int foam=0;
                for(size_t i=3;i<px.size();i+=4) if(px[i]) ++foam;
                ensure(foam>0 && foam<width*height,"Expected both foam and clear water in timing scene");
                std::cout<<"foam pixels "<<foam<<"\n";
            }
        }
        glDeleteQueries(1,&query);
    }
    return 0;
} catch(std::exception const& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
