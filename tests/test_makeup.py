"""Check private MakeUp 9.6b water, including stock normal and alternate shadow paths."""
from test_spooklementary import arguments, check_pack
import export_makeup as em


def validate(texts, z):
    assert "block.10008 = minecraft:water" in texts["shaders/block.properties"]
    vertex = z.read(em.PRIVATE_VERTEX).decode()
    fragment = z.read(em.PRIVATE_FRAGMENT).decode()
    for stage in (vertex, fragment):
        assert "texelFetch" not in stage
        assert stage.count("texture2DLod(colortex22,") == 2
        assert "vec2(0.25, 0.5)" in stage and "vec2(0.75, 0.5)" in stage
    assert vertex.count("float fppHeight = fppOpenWater(") == 1
    assert "mc_Entity.x == ENTITY_WATER && fppClearance > 2.0" in vertex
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
