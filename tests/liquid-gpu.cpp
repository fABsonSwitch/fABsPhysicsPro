// Windows only, isolated offscreen OpenGL check. No Minecraft or Arke calls.
#include <vector>
#include <algorithm>
#include <chrono>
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
    bool const bench=argc==3 && std::string(argv[2])=="--filter-bench";
    bool const optics=argc==3 && std::string(argv[2])=="--optics";
    ensure(argc==2 || bench || optics || (argc==3 && std::string(argv[2])=="--water"),"Usage liquid-gpu ROOT [--water|--filter-bench|--optics]");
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
    API(void,glActiveTexture,GLenum);
    API(void,glGetActiveUniform,GLuint,GLuint,GLsizei,GLsizei*,GLint*,GLenum*,char*);
    API(void,glUniform2f,GLint,GLfloat,GLfloat);
    API(void,glUniform3f,GLint,GLfloat,GLfloat,GLfloat);
    API(void,glGenFramebuffers,GLsizei,GLuint*);
    API(void,glBindFramebuffer,GLenum,GLuint);
    API(void,glFramebufferTexture2D,GLenum,GLenum,GLenum,GLuint,GLint);
    API(GLenum,glCheckFramebufferStatus,GLenum);
    API(void,glDrawBuffers,GLsizei,GLenum const*);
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
    if(bench) {
        // Separate output for the second pass keeps repeated inputs identical.
        constexpr int w=1920,h=1080;
        GLuint images[3]{},stages[2]{};
        glGenTextures(3,images);
        std::vector<float> field(w*h),zero(w*h);
        for(int i=0;i<3;++i) {
            glBindTexture(GL_TEXTURE_2D,images[i]);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D,0,0x8235,w,h,0,0x8d94,GL_INT,zero.data());
            glBindImageTexture(i,images[i],0,GL_FALSE,0,0x88ba,0x8235);
        }
        float const camera[]={1,0,0,0,0,1.7f,0,0,0,0,1,0,0,0,0,1};
        for(int i=0;i<2;++i) {
            auto p=stages[i]=program({compile(i?"horizontal.csh":"vertical.csh",0x91b9)});
            glUseProgram(p);
            glUniform1i(glGetUniformLocation(p,"fppLiquidDepth"),i?2:0);
            glUniform1i(glGetUniformLocation(p,"fppLiquidTemp"),1);
            glUniformMatrix4fv(glGetUniformLocation(p,"gbufferProjection"),1,GL_FALSE,camera);
        }
        auto run=[&]{
            for(auto p:stages) {
                glUseProgram(p);
                glDispatchCompute((w+15)/16,(h+15)/16,1);
                glMemoryBarrier(0xffffffffu);
            }
        };
        for(int span:{0,96,640}) {
            for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
                bool const wet=std::abs(x-w/2)<span/2 && (x+y*13)%19 && y>50;
                field[y*w+x]=wet?1.f/(1.25f+.001f*(x%199)+.08f*(y%61)):0.f;
            }
            for(int i=0;i<3;++i) {
                glBindTexture(GL_TEXTURE_2D,images[i]);
                glTexSubImage2D(GL_TEXTURE_2D,0,0,0,w,h,0x8d94,GL_INT,i?zero.data():field.data());
            }
            for(int i=0;i<12;++i)run();
            glFinish();
            std::vector<double> ms;
            for(int i=0;i<15;++i) {
                auto start=std::chrono::steady_clock::now();
                for(int j=0;j<8;++j)run();
                glFinish();
                ms.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()/8);
            }
            glBindTexture(GL_TEXTURE_2D,images[2]);
            glGetTexImage(GL_TEXTURE_2D,0,0x8d94,GL_INT,field.data());
            ensure(!glGetError(),"filter benchmark");
            size_t live=0;
            for(auto d:field){ensure(std::isfinite(d) && d>=0 && d<1,"filter range");live+=d>0;}
            ensure(span?live>size_t(span*900):!live,"filter coverage");
            std::sort(ms.begin(),ms.end());
            std::cout<<"1920x1080 span "<<span<<" pixels "<<live<<" median "<<ms[7]<<" ms\n";
            std::ofstream out(root/("depth-"+std::to_string(span)+".bin"),std::ios::binary);
            out.write(reinterpret_cast<char const*>(field.data()),field.size()*sizeof(float));
            ensure(out.good(),"benchmark output");
        }
        return 0;
    }
    if(argc==3 && !optics) {
        pair("clock.vsh","clock.fsh");
        pair("water.vsh","water.fsh");
        std::cout<<"Clock and Overworld water linked\n";
        return 0;
    }
    auto draw=pair("ball.vsh","ball.fsh");
    auto resolve=pair("resolve.vsh","resolve.fsh");
    GLuint composite{},carriers[2]{};
    if(std::filesystem::exists(root/"composite.vsh")) {
        composite=pair("composite.vsh","composite.fsh");
        carriers[0]=pair("gbuffers_textured.vsh","gbuffers_textured.fsh");
        carriers[1]=pair("gbuffers_textured_lit.vsh","gbuffers_textured_lit.fsh");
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
    if(composite) {
        // Send a sheet of real markers through the pack's particle programs,
        // then shade it with the pack's composite. Synthetic daylight, no terrain.
        float const a=1.7f,nearZ=.05f,farZ=256.f;
        float const c=-(farZ+nearZ)/(farZ-nearZ),d=-2*farZ*nearZ/(farZ-nearZ);
        float const proj[]={a,0,0,0, 0,a,0,0, 0,0,c,-1, 0,0,d,0};
        float const inverse[]={1/a,0,0,0, 0,1/a,0,0, 0,0,0,1/d, 0,0,-1,c/d};
        float const identity[]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
        auto texture=[&](std::vector<float> const& data,int size) {
            GLuint id{};
            glGenTextures(1,&id);
            glBindTexture(GL_TEXTURE_2D,id);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
            glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_NEAREST);
            glTexImage2D(GL_TEXTURE_2D,0,0x8814,size,size,0,GL_RGBA,GL_FLOAT,data.data());
            return id;
        };
        auto flat=[&](float r,float g,float b,float w,int size=64) {
            std::vector<float> data;
            for(int i=0;i<size*size;++i) data.insert(data.end(),{r,g,b,w});
            return texture(data,size);
        };
        auto const black=flat(0,0,0,0),sky=flat(20,20,20,1,256),base=flat(.02f,.03f,.04f,.25f),mask=flat(0,0,0,.5f);
        std::vector<float> header(4*n*n);
        header[0]=512;
        header[16]=2;header[17]=512;header[18]=1;header[19]=-4096;
        auto const horizon=texture(header,n);
        // Use the same normalized 16-bit transmission format as the shader pack.
        auto const refract=pair("resolve.vsh","transmit.fsh");
        GLuint outputs[3]{flat(0,0,0,0),flat(0,0,0,0),flat(0,0,0,0)},fbo{},probe{};
        glBindTexture(GL_TEXTURE_2D,outputs[2]);
        glTexImage2D(GL_TEXTURE_2D,0,0x805b,n,n,0,GL_RGBA,GL_FLOAT,nullptr);
        auto const pixels=flat(0,0,0,0);
        glGenFramebuffers(1,&probe);
        glBindFramebuffer(0x8d40,probe);
        glFramebufferTexture2D(0x8d40,0x8ce0,GL_TEXTURE_2D,pixels,0);
        ensure(glCheckFramebufferStatus(0x8d40)==0x8cd5,"transmission target");
        glGenFramebuffers(1,&fbo);
        glBindFramebuffer(0x8d40,fbo);
        for(int i=0;i<3;++i) glFramebufferTexture2D(0x8d40,GLenum(0x8ce0+i),GL_TEXTURE_2D,outputs[i],0);
        GLenum const targets[]{0x8ce0,0x8ce1,0x8ce2};
        glDrawBuffers(3,targets);
        ensure(glCheckFramebufferStatus(0x8d40)==0x8cd5,"composite targets");
        auto bind=[&](GLuint p,float depth,bool active) {
            auto const scene=flat(depth,depth,depth,1);
            glUseProgram(p);
            GLint count{},units=0,images=1;
            glGetProgramiv(p,0x8b86,&count);
            for(int i=0;i<count;++i) {
                char name[256]{};
                GLint size{};
                GLenum type{};
                glGetActiveUniform(p,i,sizeof name,nullptr,&size,&type,name);
                std::string const key=name;
                auto const at=glGetUniformLocation(p,name);
                if(at<0) continue;
                if(type>=0x904c && type<=0x906c) {
                    glUniform1i(at,key=="fppLiquidDepth"?0:images++);
                    continue;
                }
                bool const sampler=(type>=0x8b5d && type<=0x8b64) || (type>=0x8dc0 && type<=0x8dd8);
                if(!sampler) continue;
                glUniform1i(at,units);
                glActiveTexture(GLenum(0x84c0+units++));
                if(type!=0x8b5e) continue;
                auto id=black;
                if(key=="depthtex0" || key=="depthtex1") id=scene;
                else if(key=="colortex4") id=sky;
                else if(key=="colortex2") id=base;
                else if(key=="colortex7") id=mask;
                else if(active && (key=="colortex17" || key=="colortex18")) id=horizon;
                glBindTexture(GL_TEXTURE_2D,id);
            }
            glActiveTexture(0x84c0);
            auto matrix=[&](char const* name,float const* value) {
                glUniformMatrix4fv(glGetUniformLocation(p,name),1,GL_FALSE,value);
            };
            for(auto name:{"gbufferModelView","gbufferModelViewInverse","gbufferPreviousModelView",
                           "shadowModelView","shadowProjection"}) matrix(name,identity);
            matrix("gbufferProjection",proj);
            matrix("gbufferPreviousProjection",proj);
            matrix("gbufferProjectionInverse",inverse);
            glUniform2f(glGetUniformLocation(p,"texelSize"),1.f/n,1.f/n);
            glUniform1f(glGetUniformLocation(p,"near"),nearZ);
            glUniform1f(glGetUniformLocation(p,"far"),farZ);
            glUniform1f(glGetUniformLocation(p,"sunElevation"),.5f);
            glUniform3f(glGetUniformLocation(p,"sunPosition"),30,80,40);
            glUniform3f(glGetUniformLocation(p,"cameraPosition"),0,70,0);
            glUniform3f(glGetUniformLocation(p,"previousCameraPosition"),0,70,0);
        };
        float weakest=1;
        for(int variant=0;variant<4;++variant) {
            bool const active=variant&1;
            std::fill(raw.begin(),raw.end(),0);
            glBindTexture(GL_TEXTURE_2D,image);
            glTexImage2D(GL_TEXTURE_2D,0,0x8235,n,n,0,0x8d94,GL_INT,raw.data());
            glBindImageTexture(0,image,0,GL_FALSE,0,0x88ba,0x8235);
            bind(carriers[variant/2],1,active);
            glMatrixMode(GL_PROJECTION);
            glLoadMatrixf(proj);
            glMatrixMode(GL_MODELVIEW);
            glLoadIdentity();
            glBegin(GL_QUADS);
            glColor4ub(106,177,219,64);
            float const r=249.f/2048;
            for(int j=-3;j<=3;++j) for(int i=-3;i<=3;++i) for(int k=0;k<4;++k) {
                int const x=(k==1 || k==2),y=k>=2;
                glTexCoord2f(float(498+x)/2048.f,float(1728+y)/2048.f);
                glVertex3f(.05f*i+(x?r:-r),.05f*j+(y?r:-r),-1.2f);
            }
            glEnd();
            glMemoryBarrier(0xffffffffu);
            glBindTexture(GL_TEXTURE_2D,image);
            glGetTexImage(GL_TEXTURE_2D,0,0x8d94,GL_INT,raw.data());
            ensure(!glGetError() && raw[n/2*n+n/2] && !raw[0],"particle program lost the marker");
            auto shade=[&](float depth) {
                bind(composite,depth,active);
                glMatrixMode(GL_PROJECTION);
                glLoadIdentity();
                glBegin(GL_QUADS);
                for(int k=0;k<4;++k) {
                    int const x=(k==1 || k==2),y=k>=2;
                    glTexCoord2f(float(x),float(y));
                    glVertex3f(x?1.f:-1.f,y?1.f:-1.f,0);
                }
                glEnd();
                ensure(!glGetError(),"composite draw");
                std::vector<float> color(4*n*n);
                glReadBuffer(0x8ce0);
                glReadPixels(0,0,n,n,GL_RGBA,GL_FLOAT,color.data());
                ensure(!glGetError(),"composite readback");
                glBindFramebuffer(0x8d40,probe);
                glUseProgram(refract);
                glActiveTexture(0x84c0);
                glBindTexture(GL_TEXTURE_2D,outputs[2]);
                glUniform1i(glGetUniformLocation(refract,"colortex11"),0);
                glRectf(-1,-1,1,1);
                std::vector<float> pattern(4*n*n);
                glReadBuffer(0x8ce0);
                glReadPixels(0,0,n,n,GL_RGBA,GL_FLOAT,pattern.data());
                ensure(!glGetError(),"transmission readback");
                glBindFramebuffer(0x8d40,fbo);
                int shifts=0;
                for(int i=0;i<n*n;++i) {
                    auto const* pixel=pattern.data()+4*i;
                    ensure(std::isfinite(pixel[0]) && std::isfinite(pixel[1]),"invalid refracted UV");
                    bool const shifted=int(pixel[0]*n)!=i%n || int(pixel[1]*n)!=i/n;
                    if(!raw[i] || depth<=.5f) ensure(!shifted && pixel[2]==0,"distorted foreground or background");
                    else {
                        ensure(pixel[2]>.49f && pixel[2]<.51f,"lost transmission coverage");
                        shifts+=shifted;
                    }
                }
                if(depth==1) {
                    std::cout<<"displaced liquid samples "<<shifts<<'\n';
                    ensure(shifts>0,"no distortion over liquid");
                }
                return color;
            };
            auto const open=shade(1);
            auto const hidden=shade(.5f); // terrain at about 0.1 blocks
            float const source[]{.02f,.03f,.04f,.25f};
            if(optics) {
                // Same sphere sheet at 1.2 blocks. Move only the opaque
                // background to isolate light absorbed through the stream.
                auto through=[&](float distance) {
                    float const z=.5f*(1.f-c+d/distance);
                    auto const plane=shade(z);
                    for(int i=0;i<n*n;++i) for(int k=0;k<4;++k) {
                        ensure(std::isfinite(plane[4*i+k]),"nonfinite liquid over terrain");
                        if(!raw[i]) ensure(plane[4*i+k]==source[k],"changed dry pixels");
                    }
                    return (1.f-plane[4*(n/2*n+n/2)+3])/.75f;
                };
                float const thin=through(1.4f),mid=through(3.f),thick=through(12.f);
                std::cout<<"transmission at 1.4, 3, 12 blocks: "<<thin<<", "<<mid<<", "<<thick<<std::endl;
                ensure(thin<=1.0001f && thin>mid && mid>thick && thick>=-0.0001f,
                       "transmission must fall with scene distance");
            }
            int touched=0;
            for(int i=0;i<n*n;++i) {
                bool const liquidPixel=raw[i]!=0;
                touched+=liquidPixel;
                for(int k=0;k<4;++k) {
                    ensure(hidden[4*i+k]==source[k],"liquid leaked through terrain");
                    ensure(std::isfinite(open[4*i+k]),"finite color");
                    if(!liquidPixel) ensure(open[4*i+k]==source[k],"pixel without liquid changed");
                }
                // Coverage added over the existing translucent layer.
                if(liquidPixel) weakest=std::min(weakest,1-(1-open[4*i+3])/.75f);
            }
            auto const* center=&open[4*(n/2*n+n/2)];
            std::cout<<"carrier "<<variant/2<<" horizon "<<active<<" pixels "<<touched<<" center "
                     <<center[0]<<" "<<center[1]<<" "<<center[2]<<" "<<center[3]
                     <<" coverage "<<1-(1-center[3])/.75f<<'\n';
            if(weakest>=.4f) ensure(center[2]>center[0],"water tint");
        }
        std::cout<<"weakest liquid coverage "<<weakest<<std::endl;
        ensure(weakest>=.4f,"liquid surface is nearly transparent");
    }
    return 0;
} catch(std::exception const& e) {
    std::cerr<<e.what()<<"\n";
    return 1;
}
