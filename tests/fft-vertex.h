#pragma once

// Isolated offscreen test using the actual water vertex entry point. Capture
// after the real FFT dispatch and before clipping, without a fragment shader.
static void captureWater(GLuint vertex, float material, GLuint clock, GLuint offsets) {
#pragma warning(push)
#pragma warning(disable:4191)
    API(GLuint,glCreateProgram);
    API(void,glAttachShader,GLuint,GLuint);
    API(void,glBindAttribLocation,GLuint,GLuint,char const*);
    API(GLint,glGetAttribLocation,GLuint,char const*);
    API(void,glVertexAttrib4f,GLuint,GLfloat,GLfloat,GLfloat,GLfloat);
    API(void,glTransformFeedbackVaryings,GLuint,GLsizei,char const* const*,GLenum);
    API(void,glLinkProgram,GLuint);
    API(void,glGetProgramiv,GLuint,GLenum,GLint*);
    API(void,glGetProgramInfoLog,GLuint,GLsizei,GLsizei*,char*);
    API(void,glUseProgram,GLuint);
    API(GLint,glGetUniformLocation,GLuint,char const*);
    API(void,glUniform1i,GLint,GLint);
    API(void,glUniform1f,GLint,GLfloat);
    API(void,glUniform3f,GLint,GLfloat,GLfloat,GLfloat);
    API(void,glUniformMatrix4fv,GLint,GLsizei,GLboolean,GLfloat const*);
    API(void,glGenBuffers,GLsizei,GLuint*);
    API(void,glBufferData,GLenum,ptrdiff_t,void const*,GLenum);
    API(void,glBindBuffer,GLenum,GLuint);
    API(void,glBindBufferBase,GLenum,GLuint,GLuint);
    API(void,glBeginTransformFeedback,GLenum);
    API(void,glEndTransformFeedback);
    API(void,glGetBufferSubData,GLenum,ptrdiff_t,ptrdiff_t,void*);
    API(void,glActiveTexture,GLenum);
#pragma warning(pop)
    GLuint const p=glCreateProgram();
    glAttachShader(p,vertex);
    glBindAttribLocation(p,11,"mc_Entity");
    char const* varyings[]={"gl_Position","fppDepth"};
    glTransformFeedbackVaryings(p,2,varyings,0x8C8C);
    glLinkProgram(p);
    GLint ok{};
    glGetProgramiv(p,0x8b82,&ok);
    if(!ok) {
        char message[4096]{};
        glGetProgramInfoLog(p,sizeof(message),nullptr,message);
        std::cerr<<message<<"\n";
        throw std::runtime_error("Water transform feedback link");
    }
    glUseProgram(p);
    auto loc=[&](char const* name){return glGetUniformLocation(p,name);};
    glActiveTexture(0x84c2);
    glBindTexture(GL_TEXTURE_2D,offsets);
    glActiveTexture(0x84c0);
    glBindTexture(GL_TEXTURE_2D,clock);
    glUniform1i(loc("colortex22"),0);
    glUniform1i(loc("fppFftOffsets"),2);
    glUniform1i(loc("fppRippleClock"),1);
    float const identity[]={1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
    for(auto name:{"gbufferModelView","gbufferModelViewInverse","gbufferProjection","gbufferProjectionInverse"})
        glUniformMatrix4fv(loc(name),1,GL_FALSE,identity);
    glUniform3f(loc("cameraPosition"),608,62,-3552);
    glUniform1f(loc("far"),256);
    glUniform1f(loc("near"),.05f);
    glUniform1f(loc("viewWidth"),1280);
    glUniform1f(loc("viewHeight"),720);
    auto const attr=glGetAttribLocation(p,"mc_Entity");
    ensure(attr>0,"Missing material attribute");
    glVertexAttrib4f(attr,material,0,0,0);
    glNormal3f(0,1,0);
    float const points[][3]={{.25f,.888f,-.25f},{.625f,.888f,-.875f},{-.375f,.888f,-.125f},{-.5f,.888f,-.75f}};
    glVertexPointer(3,GL_FLOAT,0,points);
    glEnableClientState(GL_VERTEX_ARRAY);
    glEnable(0x8c89);
    constexpr GLenum target=0x8c8e;
    GLuint buffer;
    using Output=std::array<std::array<float,5>,4>;
    glGenBuffers(1,&buffer);
    glBindBuffer(target,buffer);
    glBufferData(target,sizeof(Output),nullptr,0x88e1);
    glBindBufferBase(target,0,buffer);
    ensure(glGetError()==0,"Water vertex capture setup");
    auto draw=[&](int alpha,float height) {
        float const motion[]={height,1,1,751};
        glTexSubImage2D(GL_TEXTURE_2D,0,2,0,1,1,GL_RGBA,GL_FLOAT,motion);
        glColor4ub(255,255,255,static_cast<GLubyte>(alpha));
        glBeginTransformFeedback(GL_POINTS);
        glDrawArrays(GL_POINTS,0,4);
        glEndTransformFeedback();
        Output data{};
        glGetBufferSubData(target,0,sizeof(data),data.data());
        ensure(glGetError()==0,"Water vertex capture");
        return data;
    };
    auto const deepOff=draw(160,0),deepOn=draw(160,1),shallowOff=draw(130,0),shallowOn=draw(130,1);
    auto delta=[](Output const& a,Output const& b) {
        float peak=0;
        for(size_t i=0;i<a.size();++i) for(size_t c=0;c<4;++c) {
            ensure(std::isfinite(a[i][c]) && std::isfinite(b[i][c]),"Nonfinite gl_Position");
            peak=std::max(peak,std::abs(a[i][c]-b[i][c]));
        }
        return peak;
    };
    float const peak=delta(deepOn,deepOff),shore=delta(shallowOn,shallowOff);
    std::cout<<"Vertex capture material="<<material<<" depths="<<deepOn[0][4]<<"/"<<shallowOn[0][4]
             <<" peak clip shift="<<peak<<" shallow="<<shore<<"\n";
    ensure(deepOn[0][4]>.9f && shallowOn[0][4]==0.f,"Water vertex clearance");
    ensure(peak>.0001f && shore<.00001f,"Water displacement");
    if(material==10008.f && loc("depthtex1")>=0) {
        // Supply an opaque plane 16 blocks below an untagged water face.
        // A live marker enables measurement but must not override explicit
        // zero or shallow native clearance, even above the same deep plane.
        GLuint plane;
        glGenTextures(1,&plane);
        glActiveTexture(0x84c3);
        glBindTexture(GL_TEXTURE_2D,plane);
        float const floorPixel[]={.5f,0,0,1};
        glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D,0,0x8814,1,1,0,GL_RGBA,GL_FLOAT,floorPixel);
        glUniform1i(loc("depthtex1"),3);
        glActiveTexture(0x84c0);
        auto const inactive=draw(255,1);
        float const live[]={.8f,.5f,1.f,752.f};
        glTexSubImage2D(GL_TEXTURE_2D,0,3,0,1,1,GL_RGBA,GL_FLOAT,live);
        float projectionInverse[16];
        std::copy_n(identity,16,projectionInverse);
        projectionInverse[13]=-16.f;
        glUniformMatrix4fv(loc("gbufferProjectionInverse"),1,GL_FALSE,projectionInverse);
        auto const floorOff=draw(255,0),floorOn=draw(255,1);
        auto const zero=draw(128,1),shoreline=draw(130,1);
        projectionInverse[13]=0;
        glUniformMatrix4fv(loc("gbufferProjectionInverse"),1,GL_FALSE,projectionInverse);
        auto const shelf=draw(255,1);
        float const moved=delta(floorOff,floorOn);
        std::cout<<"Projected bottom depth="<<floorOn[0][4]<<" clip shift="<<moved
                 <<" inactive="<<inactive[0][4]<<" protected="<<zero[0][4]<<"/"<<shoreline[0][4]<<"\n";
        ensure(moved>.0001f && floorOn[0][4]>.4f && inactive[0][4]==0,
               "Missing marker or untagged deep water");
        ensure(zero[0][4]==0 && shoreline[0][4]==0 && shelf[0][4]<=0 && delta(zero,shelf)<.00001f,
               "Projected depth overrode shallow water");
        glDeleteTextures(1,&plane);
    }
    glDisableClientState(GL_VERTEX_ARRAY);
    glDisable(0x8c89);
    glUseProgram(0);
}
