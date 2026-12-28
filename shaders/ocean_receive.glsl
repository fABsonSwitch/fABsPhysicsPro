    vec4 oceanTag=floor(gl_Color*255.0+0.5);
    if(oceanTag.r==251.0 && oceanTag.g>=141.0 && oceanTag.g<=143.0 && oceanTag.a==253.0 && oceanTag.b>=128.0) {
        vec2 oceanUv=gl_MultiTexCoord0.xy*2048.0;
        vec2 oceanPixel=floor(oceanUv+0.5);
        vec2 oceanTile=floor(oceanPixel*0.5);
        if(any(greaterThan(abs(oceanUv-oceanPixel),vec2(0.16)))) return false;
        vec4 oceanValue=fppOceanPacket(oceanTag,oceanTile);
        if(oceanValue.w==0.0) return false;
        if(all(equal(oceanPixel,oceanTile*2.0)))
            imageStore(fppWindSignal,ivec2(int(oceanValue.w)-749,0),oceanValue);
        return true;
    }
