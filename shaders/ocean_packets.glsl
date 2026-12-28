// tag holds the particle colour in whole 0-255 steps and tile the two UV
// integers. Returns three controls and a storage tag, or zero when rejected.
// Integer arithmetic is needed because a 27-bit payload exceeds float precision.
vec4 fppOceanPacket(vec4 tag, vec2 tile) {
    if(tag.r!=251.0f || tag.g<141.0f || tag.g>143.0f || tag.a!=253.0f || tag.b<128.0f || tag.b>255.0f ||
       tile.x<0.0f || tile.x>1023.0f || tile.y<0.0f || tile.y>1023.0f) return vec4(0.0f,0.0f,0.0f,0.0f);
    int kind=int(tag.g)-141;
    int bits=int(tile.x)+int(tile.y)*1024+(int(tag.b)-128)*1048576;
    int x=0;
    int y=0;
    int z=0;
    bool valid=false;
    if(kind==0) {        // height, speed, horizontal scale
        x=bits%256;
        y=(bits/256)%512;
        z=bits/131072;
        valid=x<=200 && y<=300 && z>=10 && z<=200;
    } else if(kind==1) { // foam amount, foam opacity
        x=bits%256;
        y=bits/256;
        valid=x<=200 && y<=200;
    } else {             // clear, rain, thunder
        x=bits%512;
        y=(bits/512)%512;
        z=bits/262144;
        valid=x<=300 && y<=300 && z<=300;
    }
    if(!valid) return vec4(0.0f,0.0f,0.0f,0.0f);
    return vec4(float(x)*0.01f,float(y)*0.01f,float(z)*0.01f,751.0f+float(kind));
}
