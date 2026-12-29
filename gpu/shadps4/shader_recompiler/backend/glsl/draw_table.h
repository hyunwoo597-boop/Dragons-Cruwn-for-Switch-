// SPDX-License-Identifier: GPL-2.0-or-later
// Where a draw's constants are, handed to the shader with every vertex instead of as uniforms. A uniform change ends a
// batch of merged draws, and sprites differ in little else: their colour, their place on the atlas. The uniforms stay:
// an entry of 0 (what a draw issued by itself gives) means "look there". Works on the linked OpenGL ES text.
#pragma once

#include <array>
#include <string>
#include <string_view>
#include "common/types.h"

namespace Shader::Backend::GLSL {

/// Attributes no guest vertex shader here uses; a program that does use one stays as it is.
inline constexpr u32 VertexTableLocation = 14;
inline constexpr u32 FragmentTableLocation = 15;

struct DrawTable {
    std::array<u8, 4> buffers{}; ///< the buffer behind each component
    u32 count{};                 ///< 0: the stage reads its uniforms
};
struct DrawTables {
    DrawTable vertex;
    DrawTable fragment;
};

inline constexpr u32 MaxTableDwords = 255;
inline constexpr u32 MaxTableOffset = 0xFFFFFF;
/// `offset` and `dwords` as in the uniform table. 0 when they do not fit: the shader then reads the uniform.
constexpr u32 PackTableEntry(u32 offset, u32 dwords) {
    if (dwords == 0) {
        return 1; // nothing bound: every read is out of bounds and gives 0
    }
    return dwords > MaxTableDwords || offset > MaxTableOffset ? 0 : dwords << 24 | offset;
}

/// The buffers named by "<prefix>load(<buffer>," calls; everything when a call names none.
inline u64 LoadedBuffers(std::string_view text, std::string_view prefix) {
    u64 loaded = 0;
    const std::string call = std::string(prefix) + "load(";
    for (size_t at = text.find(call); at != text.npos; at = text.find(call, at + 1)) {
        size_t end = at + call.size();
        if (text.substr(end, 4) == "int ") {
            continue; // the function itself
        }
        u32 buffer = 0;
        const size_t digits = end;
        while (end < text.size() && text[end] >= '0' && text[end] <= '9' && buffer < 64) {
            buffer = buffer * 10 + u32(text[end++] - '0');
        }
        if (end == digits || buffer >= 64) {
            return ~0ull;
        }
        loaded |= 1ull << buffer;
    }
    return loaded;
}

inline bool AddDrawTable(std::string& source, std::string_view prefix, std::string_view declaration,
                         std::string_view value, DrawTable& table) {
    const u64 loaded = LoadedBuffers(source, prefix);
    const std::string buffers = std::string(prefix) + "buffers[";
    const size_t uniform = source.find("uniform uvec2 " + buffers);
    const size_t line = uniform == source.npos ? source.npos : source.find('\n', uniform);
    DrawTable wanted;
    for (u32 buffer = 0; buffer < 64; ++buffer) {
        if (loaded >> buffer & 1) {
            if (wanted.count == wanted.buffers.size()) {
                return false;
            }
            wanted.buffers[wanted.count++] = u8(buffer);
        }
    }
    if (wanted.count == 0 || line == source.npos) {
        return false;
    }
    const std::string name = std::string(prefix) + "table";
    std::string function(declaration);
    function += "uvec2 " + name + "(int s){uint w=";
    for (u32 i = 0; i + 1 < wanted.count; ++i) {
        function += "s==" + std::to_string(wanted.buffers[i]) + "?" + std::string(value) + "." + "xyzw"[i] + ":";
    }
    function += std::string(value) + "." + "xyzw"[wanted.count - 1] + ";return w!=0u?uvec2(w&0xffffffu,w>>24u):" + buffers + "s];}\n";
    const std::string from = buffers + "s].";
    const std::string to = name + "(s).";
    for (size_t at = source.find(from); at != source.npos; at = source.find(from, at + to.size())) {
        source.replace(at, from.size(), to);
    }
    source.insert(line + 1, function);
    table = wanted;
    return true;
}

/// Only for vertex stages that do not ask which vertex or instance they run for.
inline DrawTables AddDrawTables(std::string& vertex, std::string& fragment) {
    DrawTables tables;
    constexpr std::string_view Main = "void main(){";
    const size_t main = vertex.rfind(Main);
    if (main == vertex.npos || vertex.find("layout(location=14)") != vertex.npos ||
        vertex.find("layout(location=15)") != vertex.npos) {
        return tables;
    }
    if (AddDrawTable(fragment, "fs_", "flat in uvec4 dcp_ft;\n", "dcp_ft", tables.fragment)) {
        vertex.insert(main + Main.size(), "dcp_ft=dcp_fa;");
        vertex.insert(main, "layout(location=15) in uvec4 dcp_fa;\nflat out uvec4 dcp_ft;\n");
    }
    AddDrawTable(vertex, "vs_", "layout(location=14) in uvec4 dcp_vt;\n", "dcp_vt", tables.vertex);
    return tables;
}

} // namespace Shader::Backend::GLSL
