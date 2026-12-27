if(isWater && fppRippleLayer>0.999 && abs(worldSpaceNormal.y)>0.9995 && isEyeInWater==0 && dot(viewPos,viewPos)<144.0) {
        vec2 pos=mod((gbufferModelViewInverse*vec4(viewPos,1.0)).xz+cameraPosition.xz,128.0);
        vec2 cell=floor(pos-0.5);
        float y=texelFetch2D(fppRippleClock,ivec2(3,int(fppRippleLayer+0.5)-1),0).x;
        float now=texelFetch2D(fppRippleClock,ivec2(4,0),0).x+1.0;
        float w=clamp(length(fwidth(pos))*0.5,0.012,0.03);
        float ring=0.0;
        for(int j=0;j<4;j++){
            vec2 q=mod(cell+vec2(j%2,j/2),32.0);
            vec4 hit=texelFetch2D(fppRippleClock,ivec2(5+int(q.x+q.y*32.0),0),0);
            float age=now-hit.w;
            if(hit.z!=y || !(age>=0.0 && age<0.32)) continue;
            float d=length(mod(pos-hit.xy+64.0,128.0)-64.0);
            float delta=d-(0.032+age*1.05);
            float crest=1.0-smoothstep(w*0.20,w*1.45,abs(delta));
            float second=0.40*(1.0-smoothstep(0.0,w,abs(delta+0.055)))*smoothstep(0.06,0.14,age);
            ring=max(ring,(crest+second)*(1.0-smoothstep(0.08,0.32,age)));
        }
        if(ring>0.0) {
            float a=0.46*ring*(1.0-smoothstep(49.0,144.0,dot(viewPos,viewPos)));
            vec4 base=gl_FragData[0];
            vec3 light=max(fppFftLight*5.0,(Indirect_lighting+Direct_lighting)*0.14);
            float alpha=mix(base.a,1.0,a);
            gl_FragData[0]=vec4(mix(base.rgb*base.a,light,a)/max(alpha,1e-6),alpha);
        }
    }
