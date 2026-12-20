// Tests for the text configuration parser (fsw/utility/ptree) and the sky (fsw/sky): the tokens, numbers, scopes,
// variables and errors of PTree / FScope; level.sky's handlers on Train1's settings (as text: no game data needed);
// the dome's and the flat's geometry; the fog row (RenderViewport) against the values read in the PCSX2 rig.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "interface/crc.h"
#include "scene/material.h"
#include "scene/viewport.h"
#include "sky/sky.h"
#include "utility/ptree.h"
#include "utility/zero_file.h"

using namespace fsw;

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            ++g_failures;                                                              \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                \
        }                                                                              \
    } while (0)

static bool Near(float a, float b, float eps) { return std::fabs(a - b) <= eps; }

static void parse(config::PTree& t, const char* text) { t.AddText("test.cfg", text, std::strlen(text)); }

static void testTokens() {
    config::PTree t;
    parse(t,
          "// a comment line\n"
          "Ints(1, -2, +3, 0x1f, 0b101, 7k);\n"
          "Floats(1.5, -0.25, .5, 50%, 2.0m);\n"
          "Strings(\"a b\", 'c', \"\");\n"
          "Outer(4)\n{\n\tInner(\"x\"); / comment after a slash\n\tInner(\"y\");\n}\n");
    CHECK(t.errors.empty());
    config::FScope* g = t.GetGlobalScope();
    config::FScope* f = g->NextFunction();
    CHECK(f && f->Name() == "Ints" && f->NameCrc() == CalcLowerCRC("ints") && f->ArgCount() == 6);
    if (f) {
        CHECK(f->NextArgInteger() == 1);
        CHECK(f->NextArgInteger() == -2);
        CHECK(f->NextArgInteger() == 3);
        CHECK(f->NextArgInteger() == 0x1f);
        CHECK(f->NextArgInteger() == 5);
        const config::Value* v = f->NextArgument();  // an integer with a suffix: a float scaled by 1e3
        CHECK(v && v->type == config::ValueType::Float && Near(v->f, 7000.0f, 1e-3f));
    }
    f = g->NextFunction();
    CHECK(f && f->Name() == "Floats");
    if (f) {
        CHECK(Near(f->NextArgFloat(), 1.5f, 1e-6f));
        CHECK(Near(f->NextArgFloat(), -0.25f, 1e-6f));
        CHECK(Near(f->NextArgFloat(), 0.5f, 1e-6f));
        CHECK(Near(f->NextArgFloat(), 0.5f, 1e-6f));     // 50%
        CHECK(Near(f->NextArgFloat(), 0.002f, 1e-7f));   // 2.0m
    }
    f = g->NextFunction();
    CHECK(f && f->Name() == "Strings");
    if (f) {
        CHECK(std::string(f->NextArgString()) == "a b");
        CHECK(std::string(f->NextArgString()) == "c");
        CHECK(std::string(f->NextArgString()).empty());
    }
    f = g->NextFunction();
    CHECK(f && f->Name() == "Outer" && f->ArgCount() == 1);
    if (f) {
        config::FScope* a = f->NextFunction();
        config::FScope* b = f->NextFunction();
        CHECK(a && b && !f->NextFunction());
        if (a && b) {
            CHECK(std::string(a->NextArgString()) == "x");
            CHECK(std::string(b->NextArgString()) == "y");
        }
        CHECK(f->GetFunction("inner", false) == a);  // by CalcLowerCRC
        CHECK(!f->GetFunction("missing", false));
    }
    CHECK(!g->NextFunction());
}

static void testVariables() {
    config::PTree t;
    parse(t,
          "size = 12;\n"
          "enum { A, B = 5, C };\n"
          "Use(size, B, C)\n{\n\tlocal = 2.5;\n\tInner(local, size);\n}\n");
    CHECK(t.errors.empty());
    config::FScope* g = t.GetGlobalScope();
    config::FScope* use = g->NextFunction();
    CHECK(use && use->Name() == "Use");
    if (!use) return;
    CHECK(use->NextArgInteger() == 12);
    CHECK(use->NextArgInteger() == 5);
    CHECK(use->NextArgInteger() == 6);
    config::FScope* inner = use->NextFunction();
    CHECK(inner != nullptr);
    if (inner) {
        CHECK(Near(inner->NextArgFloat(), 2.5f, 1e-6f));  // a variable of the parent scope
        CHECK(inner->NextArgInteger() == 12);             // of the global scope
    }
    auto a = g->FindVariableInScope(CalcLowerCRC("a"));
    CHECK(a && a->GetInteger() == 0);
    CHECK(!use->FindVariableInScope(CalcLowerCRC("size")) && use->FindVariableVisible(CalcLowerCRC("size")));
}

static void testErrors() {
    config::PTree t;
    parse(t, "Bad(1;\n");
    CHECK(!t.errors.empty());
    config::PTree u;
    parse(u, "F(\"text\");\n");
    config::FScope* f = u.GetGlobalScope()->NextFunction();
    CHECK(f != nullptr);
    if (f) {
        std::vector<std::string> errs;
        f->errors = &errs;
        CHECK(f->NextArgInteger() == 0);  // a string where an integer is expected: an error, the original's value
        CHECK(!errs.empty());
    }
    CHECK(config::IsLegalIdent("Dome") && !config::IsLegalIdent("enum") && !config::IsLegalIdent("9x"));
}

// Train1's level.sky (the pak memory file, as text)
static const char kTrain1Sky[] =
    "BloomInfo() { Enable(0); }\n"
    "SkyInfo()\n{\n\tFogColor(90, 100, 110);\n\tFogRange(600.000000, 900.000000);\n\tFogDensity(0.010000);\n"
    "\tFogType(1);\n\tVisibilityRange(1500.000000);\n\tAmbientColor(20, 20, 20);\n\tEnable(2581);\n}\n"
    "SunInfo()\n{\n\tAngle(270.000000);\n\tColor(0, 0, 0);\n\tTexture(\"\");\n}\n"
    "FlatInfo()\n{\n\tHeight(120.000000, 120.000000);\n\tTexture(\"TR_SKY_flat_01.dds\");\n"
    "\tTextureSpeed(1.000000, 1.000000);\n\tTexture(\"TR_sky_flat_02.dds\");\n\tTextureSpeed(2.000000, 0.500000);\n"
    "\tColor(50, 50, 50, 225);\n\tModulate(1);\n\tTileSize(150.000000);\n\tFadeEnable(1);\n"
    "\tFadeRange(250.000000, 1000.000000);\n}\n"
    "DomeInfo()\n{\n\tTexture(\"TR_sky_dome.dds\");\n\tAngle(310.000000);\n\tDomeSize(10);\n"
    "\tIntensityScale(1.500000);\n\tLight(0)\n\t{\n\t\tPosition(90.000000, 45.000000);\n\t\tRange(1.000000);\n"
    "\t\tAttenuation(2.000000);\n\t\tColor(30.000027, 30.000027, 30.000027);\n\t\tSunRelative(0);\n\t}\n}\n";

static void testSkyConfig() {
    std::vector<MemFileEntry> files(1);
    files[0].crc = CalcLowerCRC("level.sky");
    files[0].data = reinterpret_cast<const uint8_t*>(kTrain1Sky);
    files[0].size = sizeof kTrain1Sky - 1;
    ZeroFile::AddMemFiles(files, &files);
    sky::SetVideo(sky::SkyVideo{});
    scene::Scene previous;
    sky::Dome().builtFor = sky::Flat().builtFor = &previous;
    sky::Init_Sky();
    CHECK(!sky::Dome().builtFor && !sky::Flat().builtFor);
    CHECK(sky::Info().bloom);
    sky::Load_Sky("level.sky");
    CHECK(!sky::Info().bloom);
    ZeroFile::DelMemFiles(&files);
    for (const std::string& e : sky::Errors()) std::printf("level.sky: %s\n", e.c_str());
    CHECK(sky::Errors().empty());
    const sky::SkyInfo& i = sky::Info();
    CHECK(i.fogColour == 0xff5a646eu);
    CHECK(i.fogStart == 600.0f && i.fogEnd == 900.0f && Near(i.fogDensity, 0.01f, 1e-7f));
    CHECK(i.visibilityRange == 1500.0f && i.enable == 2581u && i.ambientColour == 0xff141414u);
    CHECK(i.flatColour == 0xe1323232u);
    const sky::FlatEnvironment& f = sky::Flat();
    CHECK(f.height[0] == 120.0f && f.height[1] == 120.0f && f.tileSize == 150.0f && f.modulate == 1);
    CHECK(f.layers[0].texture == "TR_SKY_flat_01.dds" && f.layers[1].texture == "TR_sky_flat_02.dds");
    CHECK(f.layers[0].speed[0] == 1.0f && f.layers[1].speed[0] == 2.0f && f.layers[1].speed[1] == 0.5f);
    CHECK(f.fadeEnable && f.fadeRange[0] == 250.0f && f.fadeRange[1] == 1000.0f);
    CHECK(f.textureCount == 0);  // (SkyFlat::Build resets it)
    const sky::DomeEnvironment& d = sky::Dome();
    CHECK(d.texture == "TR_sky_dome.dds" && d.domeSize == 10 && d.intensityScale == 1.5f);
    CHECK(Near(d.angle, 310.0f / 360.0f, 1e-6f));
    CHECK(d.lightCount == 1 && d.lights[0].range == 1.0f && d.lights[0].attenuation == 2.0f);
    // the light's direction: elevation 45 degrees, azimuth 90 (sin(pi/2 - el) cos az, cos(pi/2 - el), ... sin az)
    CHECK(Near(d.lights[0].dir[1], std::sqrt(0.5f), 2e-3f) && Near(d.lights[0].dir[2], std::sqrt(0.5f), 2e-3f));
}

static void testSkyLayers() {
    // Both imported editions can draw the cloud grid in one pass
    // while keeping the dome's PS2 vertex colours and bloom marker.
    std::vector<MemFileEntry> files(1);
    files[0].crc = CalcLowerCRC("level.sky");
    files[0].data = reinterpret_cast<const uint8_t*>(kTrain1Sky);
    files[0].size = sizeof kTrain1Sky - 1;
    ZeroFile::AddMemFiles(files, &files);
    auto check = [](bool dome, bool clouds, bool second) {
        scene::Scene sc;
        sky::SkyVideo video;
        video.scene = &sc;
        video.layeredDome = dome;
        video.layeredClouds = clouds;
        video.findSurface = [second](const char* name) {
            return std::strstr(name, "_02") ? (second ? 1 : -1) : 0;
        };
        sky::SetVideo(video);
        sky::Init_Sky();
        sky::Load_Sky("level.sky");
        CHECK(sky::Errors().empty());
        using render::TextureCombine;
        CHECK(sc.materials.at(sky::Flat().material).combine ==
              (clouds && second ? TextureCombine::Clouds : TextureCombine::Standard));
        CHECK(sc.materials.at(sky::Dome().material).combine ==
              (dome ? TextureCombine::Dome : TextureCombine::Standard));
        sky::SetVideo({});
        sky::Init_Sky();
    };
    check(false, false, true);
    check(true, true, true);
    check(false, true, true);
    check(false, true, false);
    ZeroFile::DelMemFiles(&files);
}

static void testBloomAcrossLevels() {
    // A PC sky can disable bloom. A following PAL sky may omit BloomInfo
    // altogether. Its SkyInfo Enable flags must not override the default.
    const auto load = [](const char* text) {
        std::vector<MemFileEntry> files(1);
        files[0].crc = CalcLowerCRC("level.sky");
        files[0].data = reinterpret_cast<const uint8_t*>(text);
        files[0].size = std::strlen(text);
        ZeroFile::AddMemFiles(files, &files);
        sky::Init_Sky();
        sky::Load_Sky("level.sky");
        ZeroFile::DelMemFiles(&files);
        CHECK(sky::Errors().empty());
    };
    load("BloomInfo() { Enable(0); } SkyInfo() { Enable(1); }");
    CHECK(!sky::Info().bloom && sky::Info().enable == 1);
    load("SkyInfo() { Enable(0); }");
    CHECK(sky::Info().bloom && sky::Info().enable == 0);
    load("SkyInfo() { Enable(0); } BloomInfo() { Enable(1); }");
    CHECK(sky::Info().bloom && sky::Info().enable == 0);
}

static void testDome() {
    sky::DomeEnvironment env;
    env.domeSize = 4;
    env.intensityScale = 1.5f;
    sky::DomeMesh m = sky::BuildDomeMesh(env, true);
    CHECK(m.vertices.size() == size_t(12 * 5 * 5) && m.indices.size() == size_t(12 * 4 * 4 * 6));
    CHECK(m.colours.size() == m.vertices.size() && m.d3dColours.size() == m.vertices.size());
    bool unit = true, inRange = true;
    for (const auto& v : m.vertices) {
        const float l = std::sqrt(v.pos[0] * v.pos[0] + v.pos[1] * v.pos[1] + v.pos[2] * v.pos[2]);
        unit = unit && Near(l, 1.0f, 1e-4f);
        inRange = inRange && v.pos[1] >= -1e-4f;  // the upper half only
    }
    CHECK(unit && inRange);
    for (uint32_t i : m.indices) CHECK(i < m.vertices.size());
    // ambient 0.2 grey, no lights: luminance 0.2 x 0.976, grey = clamp(1.5 x 4 x lum) = 1, byte 255, mesh 0x80
    CHECK(m.d3dColours[0] == 0xffffffffu && m.colours[0] == 0x80808080u);
    CHECK(Near(m.intensity, 0.2f * (0.29f + 0.65f + 0.036f), 1e-5f));
    const auto layered = sky::BuildDomeMesh(env, true, true);
    CHECK(layered.vertices.size() == m.vertices.size() && layered.indices == m.indices);
    CHECK(layered.colours[0] == 0x4a333333u);
    CHECK(Near(layered.intensity, m.intensity, 1e-5f));
    env.ambient[0] = env.ambient[1] = env.ambient[2] = 0.02f;  // grey 1.5 x 4 x 0.01952 = 0.1171 -> 29
    m = sky::BuildDomeMesh(env, false);
    CHECK((m.d3dColours[0] & 0xff) == 29u && (m.colours[0] & 0xff) == (29u << 7) / 255u);
    CHECK(m.vertices[0].uv[0] == 0.0f && m.vertices[0].uv[1] == 0.0f);  // untextured: no UVs
}

static void testFlat() {
    sky::FlatEnvironment env;
    env.height[0] = 120.0f, env.height[1] = 120.0f;
    env.tileSize = 150.0f;
    // far 1500, the 80 degree camera (cot 40 deg = 1.19175): 5 cells along the view, 4 across
    const float cot = 1.0f / std::tan(0.6981317f);
    sky::FlatGrid g = sky::BuildFlatGrid(env, 0xe1323232u, 1500.0f, cot, 1.0f, 0.0f, 122.67f);
    CHECK(g.nx == 5 && g.nz == 4);
    CHECK(g.vertices.size() == size_t(11 * 9) && g.indices.size() == size_t(5 * 4 * 24));
    // the corner (i = -5, j = -4): along the view (1, 0) by far / nx per cell, across (0, -1) by extent / nz
    const auto& c = g.vertices[0];
    CHECK(Near(c.pos[0], -1500.0f, 1e-2f) && Near(c.pos[2], 1500.0f / cot, 1e-2f) && c.pos[1] == 122.67f);
    CHECK(Near(c.uv[0], c.pos[0] / 150.0f, 1e-5f) && c.uv[2] == c.uv[0] && c.uv[3] == c.uv[1]);
    CHECK(g.d3dColours[0] == 0x00c8c8c8u);                  // outside r = 1: alpha 0; Color x 4 = 200
    const size_t centre = size_t(5 * 9 + 4);
    CHECK(g.d3dColours[centre] == 0xe1c8c8c8u);             // the centre: alpha 225
    CHECK(g.colours[centre] == (100u | 100u << 8 | 100u << 16 | 112u << 24));  // (c << 7) / 255
    const size_t mid = size_t(5 * 9 + 4 + 2);               // j = 2: r^2 = 4 / 25, alpha (int)(225 x 0.84)
    CHECK((g.d3dColours[mid] >> 24) == uint32_t(int(225.0f * (1.0f - 4.0f / 25.0f))));
    CHECK(g.indices[0] == 0 && g.indices[1] == 1 && g.indices[2] == 9 && g.indices[3] == 10 && g.indices[4] == 9 &&
          g.indices[5] == 1);
    CHECK(g.indices[6 * 8] == 9);  // the second row starts at the next row of vertices (a + 1 after the row)
    // the texture matrix: the camera x / z x 0.4 / TileSize plus the scroll fmod(t x speed / TileSize, 1)
    env.layers[1].speed[0] = 2.0f, env.layers[1].speed[1] = 0.5f;
    const scene::Mat4 m = sky::FlatTextureMatrix(env, 1, 100.0f, 300.0f, -150.0f);
    CHECK(Near(m.m[3][0], 0.8f + std::fmod(100.0f * 2.0f / 150.0f, 1.0f), 1e-5f));
    CHECK(Near(m.m[3][1], -0.4f + std::fmod(100.0f * 0.5f / 150.0f, 1.0f), 1e-5f));
    CHECK(m.m[0][0] == 1.0f && m.m[1][1] == 1.0f && m.m[3][2] == 0.0f);
}

static void testFog() {
    // the training level at m1_500 (PCSX2 rig): start 600, end 900, density 0.01 (x 1.6), far 1500 ->
    // SetFogLinear (-0.0157333, 0.11875), the fog row (-1.2640973, 225.16731)
    float lin[2];
    scene::FogLinear(600.0f, 900.0f, 0.01f, true, 1500.0f, lin);
    CHECK(Near(lin[0], -0.015733331f, 1e-8f) && Near(lin[1], 0.11875f, 1e-7f));
    scene::Vec4 row;
    scene::FogRow(true, lin, 1500.0f, &row);
    CHECK(Near(row.x, -1.2640973f, 1e-5f) && Near(row.y, 225.16731f, 1e-3f));
    scene::FogRow(false, lin, 1500.0f, &row);
    CHECK(row.x == 255.0f && row.y == 0.0f);
    // the shader of a material without an XBShader: by the source blend and the layer count
    scene::Material m;
    m.states.v[scene::RS_SRCBLEND] = 5;
    CHECK(scene::ChooseFixedShader(m, 2).shader == scene::PS2Shader::BlendBlend);
    CHECK(scene::ChooseFixedShader(m, 1).shader == scene::PS2Shader::Blend);
    m.states.v[scene::RS_SRCBLEND] = 2;
    CHECK(scene::ChooseFixedShader(m, 1).shader == scene::PS2Shader::Decal);
    CHECK(scene::ChooseFixedShader(m, 1).lights == scene::LightSetup::Unlit);
    m.states.v[scene::RS_SRCBLEND] = 0xe;
    CHECK(scene::ChooseFixedShader(m, 1).shader == scene::PS2Shader::StencilInc);
}

int main() {
    testTokens();
    testVariables();
    testErrors();
    testSkyConfig();
    testSkyLayers();
    testBloomAcrossLevels();
    testDome();
    testFlat();
    testFog();
    std::printf("sky_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
