    vec4 last=imageLoad(fppRippleMeta,ivec2(4,0));
    float now=(last.y==stamp-1.0 && last.z==743.0) ? last.x+clamp(frameTime,0.0,0.1) : 0.0;
    imageStore(fppRippleMeta,ivec2(4,0),vec4(now,stamp,743.0,0.0));
