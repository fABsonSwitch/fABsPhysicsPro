"""Guarded edits for the four-texel FFT clock and the 3LR water adapters."""
import re


def replace(text, before, after, count=1):
    if text.count(before) != count:
        raise ValueError(f"Unexpected water adapter at {before[:52]}")
    return text.replace(before, after)


def bliss_vertex(text, paths):
    anchor = "float clearance = floor(gl_Color.a * 255.0 + 0.5) - 128.0;"
    text = replace(text, anchor, anchor + """
                if(fppUnmarkedSource(clearance,fppWorld.y)) fppDepth=-1.0;""", paths)
    # Both the original single-layer and layered paths test this same block.
    start = ("fppRippleLayer=fppFindLayer(fppWorld.y);" if "fppFindLayer(fppWorld.y)" in text
             else "if (abs(fppWorld.y - fppRippleY) < 0.05) {")
    end = "fppRippleHeight(fppWorld.xz-cameraPosition.xz+fppShift.xz);\n            }"
    text = replace(text, start, "if(clearance>=0.0 && clearance<=32.0) {\n            " + start, paths)
    return replace(text, end, end + "\n            }", paths)


def derivative_settings(text):
    # Keep an Iris toggle in SurfaceMisc. Physics Pro provides its own rain.
    return replace(text, "#define RAIN_SPLASH_EFFECT //", "//#define RAIN_SPLASH_EFFECT //")


def adapter(name, text):
    """Patch only injected water routines, leaving original lighting and IDs intact."""
    if name == "shaders/Settings.glsl":
        return derivative_settings(text)
    if name == "shaders/dimensions/all_translucent.vsh":
        return bliss_vertex(text, 2)
    if name == "shaders/program/fpp_water.glsl":
        check = "if (clearance < 0.0 || clearance > 32.0) return vertex;"
        text = replace(text, check, "")
        hook = "if (abs(fract(point.y) - 0.888) >= 0.05) return vertex;"
        text = replace(text, hook, hook + """
    if(fppUnmarkedSource(clearance,point.y)) {
        fppDepth=-1.0;
        fppFftPoint=point.xz-FPP_ORIGIN;
        fppMarked=true;
        return vertex;
    }
    """ + check)
    if name == "shaders/program/fpp_water.vsh":
        anchor = "if (clearance > 2.0 && clearance <= 32.0) {"
        text = replace(text, anchor, """if(fppUnmarkedSource(clearance,position_scene.y)) fppDepth=-1.0;
        """ + anchor)
    if name == "shaders/common/fpp_makeup_vertex.glsl":
        anchor = "float fppClearance = floor(gl_Color.a * 255.0 + 0.5) - 128.0;"
        text = replace(text, anchor, anchor + """
    if(mc_Entity.x==ENTITY_WATER && fppUnmarkedSource(fppClearance,worldposition.y)) fppDepth=-1.0;""")
    if name == "shaders/program/fpp_spooklementary.glsl":
        text = replace(text, "if (fppMarked) {", """if(mat==32000 && fppUnmarkedSource(fppClearance,position.y+cameraPosition.y)) {
        fppDepth=-1.0;
        fppMarked=true;
    } else if (fppMarked) {""")
    if name.endswith(("fpp_vsh.glsl", "fpp_fsh.glsl", "fpp_solas.glsl")):
        anchor = "float spaceAbove=floor(gl_Color.a*255.0+0.5)-128.0;"
        text = replace(text, anchor, anchor + """
    if(water && fppUnmarkedSource(spaceAbove,point.y)) fppDepth=-1.0;""",
                       2 if name.endswith("fpp_solas.glsl") else 1)
    if "fppSurfaceNormal(fppFftPoint" in text and not name.endswith("fpp_vsh.glsl"):
        # Interpolated edges between valid and unknown depths cannot lift a
        # vertex. Only a complete unknown face receives the fallback normal.
        text, count = re.subn(r"fppDepth\s*>\s*0\.0", "(fppDepth>0.0 || fppDepth<=-0.999)", text)
        if count != 1:
            raise ValueError(f"Unexpected normal gate in {name}")
    return text
