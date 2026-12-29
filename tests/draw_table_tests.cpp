// SPDX-License-Identifier: GPL-2.0-or-later
// The text of merged draws' constant tables (draw_table.h). What the shaders draw was compared with software OpenGL ES.
#include "shader_recompiler/backend/glsl/draw_table.h"
#include <cstdio>
using namespace Shader::Backend::GLSL;
#define CHECK(x) do { if (!(x)) { std::printf("FAIL line %d: %s\n", __LINE__, #x); return 1; } } while (0)
static std::string Stage(const char* p, const char* loads, const char* main) {
    const std::string n = p;
    return "#version 320 es\nuniform uvec2 " + n + "buffers[4];\nuint " + n + "load(int s,uint i){return i<" + n +
           "buffers[s].y?texelFetch(dcp_ring,int(" + n + "buffers[s].x+i)).r:0u;}\n" + loads + "\n" + main;
}
int main() {
    CHECK(PackTableEntry(5, 0) != 0 && PackTableEntry(5, 0) >> 24 == 0);
    CHECK(PackTableEntry(0, 1) == 1u << 24 && PackTableEntry(0xFFFFFF, 255) == 0xFFFFFFFF);
    CHECK(PackTableEntry(0x1000000, 1) == 0 && PackTableEntry(0, 256) == 0);
    std::string vs = Stage("vs_", "a=vs_load(0,0x1u);b=vs_load(2,0x3u);c=vs_load(0,0x2u);", "void main(){x;}\n");
    std::string fs = Stage("fs_", "a=fs_load(3,0x0u);", "void main(){dcp_guest();}\n");
    CHECK(LoadedBuffers(vs, "vs_") == 5 && LoadedBuffers(fs, "fs_") == 8 && LoadedBuffers(vs, "fs_") == 0);
    CHECK(LoadedBuffers("vs_load(k,1u)", "vs_") == ~0ull);
    const auto tables = AddDrawTables(vs, fs);
    CHECK(tables.vertex.count == 2 && tables.vertex.buffers[0] == 0 && tables.vertex.buffers[1] == 2);
    CHECK(tables.fragment.count == 1 && tables.fragment.buffers[0] == 3);
    CHECK(vs.find("void main(){dcp_ft=dcp_fa;x;}") != vs.npos && vs.find("vs_buffers[s].") == vs.npos);
    CHECK(fs.find("fs_table(s).x") != fs.npos && fs.find("flat in uvec4 dcp_ft;") != fs.npos);
    std::string many = Stage("vs_", "vs_load(0,1u)vs_load(1,1u)vs_load(2,1u)vs_load(3,1u)vs_load(4,1u)", "void main(){}\n");
    std::string none = "void main(){}\n";
    const std::string before = many;
    CHECK(AddDrawTables(many, none).vertex.count == 0 && many == before);
    std::string taken = "layout(location=15) in vec4 attr15;\n" + Stage("vs_", "vs_load(0,1u)", "void main(){}\n");
    CHECK(AddDrawTables(taken, none).vertex.count == 0);
    std::printf("ok\n");
}
