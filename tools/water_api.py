"""Opt-in Overworld water integration for Arke shader authors."""
import re

ENTRY = "shaders/world0/gbuffers_water."
STUB = "/lib/fpp_water_v1.glsl"
BRIDGE = "/lib/fpp_advanced_v1.glsl"
API = "water-v1"
INCLUDE = '#include "' + STUB + '"'
RESERVED = re.compile(r"\b(?:colortex22|fppFft\w*|fppDepth|FPP_(?:CLASSIC_SURFACE|FFT_\w*|DEPTH|ORIGIN)|fppFoamLevels)\b")


def accepts(files):
    """Require a deliberate opt-in from both stages, and exclusive FFT bindings."""
    if "shaders"+STUB not in files or "shaders/shaders.properties" not in files:
        return False
    for stage, hook in (("vsh", "fppWaterOffset"), ("fsh", "fppWaterSurface")):
        body = files.get(ENTRY+stage, "")
        if body.count(INCLUDE) != 1:
            return False
        clean = re.sub(r"/\*.*?(?:\*/|\Z)|//[^\r\n]*", "", body, flags=re.S)
        if not re.match(r"^\s*#version\s+(?:330|4[0-6]0)\s+compatibility\s*(?:\n|$)", clean):
            return False
        lines = [line.strip() for line in clean.splitlines()]
        if lines.count(INCLUDE) != 1 or lines.count("#define FPP_WATER_API 1") != 1:
            return False
        mark = lines.index(INCLUDE)
        if not re.search(r"\buniform\s+vec3\s+cameraPosition\s*;", "\n".join(lines[:mark])):
            return False
        if lines.index("#define FPP_WATER_API 1") >= mark:
            return False
        # The injected declarations must be unconditional and precede main.
        if any(re.match(r"#\s*(?:if|elif|else|endif|undef)", line) or "\\" in line for line in lines[:mark]):
            return False
        if not re.search(r"\bvoid\s+main\s*\([^)]*\)\s*\{.*?\b"+hook+r"\s*\(", "\n".join(lines[mark+1:]), re.S):
            return False
    if ENTRY+"gsh" in files or "shaders"+BRIDGE in files:
        return False
    for path, body in files.items():
        if re.search(r"\bfppWater(?:Offset|Surface)\b", body) and path not in (
                ENTRY+"vsh", ENTRY+"fsh", "shaders"+STUB):
            return False
        if RESERVED.search(body) or re.match(r"^shaders/(?:world0/)?deferred[4-7][._]", path, re.I):
            return False
    return True


def _adapt(files, defines, ocean, foam):
    if not accepts(files):
        raise ValueError("Missing water API hooks or conflicting shader resources")
    result = {"shaders"+BRIDGE: ocean + """
#ifdef FPP_FFT_VERTEX
vec3 fppWaterOffset(vec3 worldPos, bool isWater, float vertexAlpha) {
    fppFftPoint = worldPos.xz - FPP_ORIGIN;
    fppDepth = 0.0;
    float clearance = floor(vertexAlpha * 255.0 + 0.5) - 128.0;
    if (!isWater || clearance < 0.0 || clearance > 32.0 ||
        abs(fract(worldPos.y) - 0.888) >= 0.05) return vec3(0.0);
    fppDepth = max(0.0, (clearance - 2.0) / 32.0);
    return fppFftVertex(fppFftPoint, fppDepth);
}
#else
vec4 fppWaterSurface(vec3 baseNormal) {
    if (fppDepth <= 0.0) return vec4(baseNormal, 0.0);
    float crest;
    vec3 surface = fppFftNormal(fppFftPoint, fppDepth, crest);
    float coverage = 0.0;
#ifdef FPP_FFT_FOAM
    coverage = fppFftCoverage(fppFftPoint, crest, fppDepth);
#endif
    return vec4(surface, coverage);
}
#endif
"""}
    for stage in ("vsh", "fsh"):
        path = ENTRY+stage
        result[path] = files[path].replace(INCLUDE, defines+'#include "'+BRIDGE+'"')
    return result


def export_advanced(source, destination, **options):
    from advanced_water import export_pack
    return export_pack(source, destination, accepts, b"FPP-water-v1", _adapt, **options)
