            if(mod(texelFetch(fppRippleEvents,ivec2(slot,0),0).z,4.0)==1.0) {
                vec2 pos=vec2(texelFetch(fppRippleEvents,ivec2(slot,1),0).x,texelFetch(fppRippleEvents,ivec2(slot,2),0).x);
                vec2 coord=mod(floor(pos),32.0);
                imageStore(fppRippleMeta,ivec2(5+int(coord.x+32.0*coord.y),0),vec4(pos,y,now+1.0));
            }
