"""Check private MakeUp 9.6b water, including stock normal and alternate shadow paths."""
from test_spooklementary import arguments, check_pack
import export_makeup as em


def validate(texts, z):
    assert "block.10008 = minecraft:water" in texts["shaders/block.properties"]
    # Classic stays byte-identical on terrain and retains the original AO mode.
    props = "shaders/shaders.properties"
    assert b"separateAo = false" in z.read(props)
    assert z.read(em.SOLID_VERTEX).decode() == texts[em.SOLID_VERTEX]
    edits = em.separate_ao(texts, texts[props])
    assert set(edits) == {props, em.SOLID_VERTEX}
    assert edits[props].replace("separateAo = true", "separateAo = false") == texts[props]
    assert """#ifdef GBUFFER_TERRAIN
        #if AO == 0
            tintColor.rgb *= gl_Color.a;
        #endif
        tintColor.a = 1.0;
    #endif""" in edits[em.SOLID_VERTEX]
    terrain = {k for k, v in texts.items() if k.endswith(".vsh") and "#define GBUFFER_TERRAIN" in v}
    assert terrain == {"shaders/" + p + "gbuffers_terrain.vsh" for p in ("", "world0/", "world1/", "world-1/")}
    assert all('#include "/common/solid_blocks_vertex.glsl"' in texts[k] for k in terrain)
    vertex = z.read(em.PRIVATE_VERTEX).decode()
    fragment = z.read(em.PRIVATE_FRAGMENT).decode()
    for stage in (vertex, fragment):
        assert "texelFetch" not in stage
        assert stage.count("texture2DLod(colortex22,") == 2
        assert "vec2(0.25, 0.5)" in stage and "vec2(0.75, 0.5)" in stage
    assert vertex.count("float fppHeight = fppOpenWater(") == 1
    assert "if (fppWater && fppTagged && fppClearance > 2.0)" in vertex
    assert "mc_Entity.x != ENTITY_STAINED && mc_Entity.x != ENTITY_PORTAL" in vertex
    assert "if(fppWater) {  // Water" in vertex
    # The 3LR adapter adds a four-texel clock before opting into the
    # measured-depth path. A two-texel private export must not read it.
    assert "vec4 floorView=" not in vertex
    projected = em.measured_depth(vertex)
    assert "if(!fppTagged && fppSourceY && mc_Entity.x==ENTITY_WATER && isEyeInWater==0)" in projected
    assert "if(status.z==1.0 && status.w==752.0" in projected
    assert "float below=(mat3(gbufferModelViewInverse)*gap).y;" in projected
    assert "fppTagged=fppClearance>2.0;" in projected
    assert vertex.index("position.y += fppHeight") < vertex.index("gl_Position.xy += taaOffset")
    assert fragment.count("vec3 slope = fppOpenWater(") == 1
    assert fragment.count("normal_waves(") == 1
    assert fragment.index("if (blockType > 2.5)") < fragment.index("vec3 slope = fppOpenWater(")
    assert "else {\n            waterNormalBase = normal_waves(" in fragment
    assert fragment.count("uniform mat4 gbufferModelView;") == 1
    assert "refraction(fragposition, blockColor.rgb, waterNormalBase)" in fragment


if __name__ == "__main__":
    args = arguments(__doc__)
    check_pack(args.source, args.gpu, em, b"FPP-makeup",
               {em.PRIVATE_VERTEX, em.PRIVATE_FRAGMENT}, validate, [
                   {"// #define VANILLA_WATER": "#define VANILLA_WATER", "#define SHADOW_LOCK 0": "#define SHADOW_LOCK 16"},
                   {"#define AA_TYPE 2": "#define AA_TYPE 0", "#define REFRACTION 1": "#define REFRACTION 0"},
               ], args.jar, args.fft_gpu)
