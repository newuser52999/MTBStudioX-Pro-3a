// Copyright © 2026 MTBSTUDIOX — MTBSTUDIOX PRO. All rights reserved.
#pragma once
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>

namespace mtb::ai::generators::formats {
enum class InputColor { Encoded, Linear };
inline unsigned char reference_byte(double t,InputColor color){
    if(color==InputColor::Linear)
        t=t<=.0031308?12.92*t:1.055*std::pow(t,1./2.4)-.055;
    return static_cast<unsigned char>(std::lround(255.*t));
}
// The transfer is monotone. If both bin endpoints round to the same
// byte, every interior value does too. Ambiguous bins use the exact formula.
inline unsigned char display_byte(double t,InputColor color){
    if(!(t>0))return 0;
    if(t>=1)return 255;
    if(color==InputColor::Encoded)return reference_byte(t,color);
    static constexpr unsigned bins=4096;
    static const auto edges=[]{
        std::array<unsigned char,bins+1> table{};
        for(unsigned i=0;i<=bins;++i)
            table[i]=reference_byte(double(i)/bins,InputColor::Linear);
        return table;
    }();
    const auto i=static_cast<unsigned>(t*bins);
    return edges[i]==edges[i+1]?edges[i]:reference_byte(t,color);
}
namespace detail {
// Input is packed top-down RGB. BMP and AVI share a bottom-up BGR24 DIB.
// The frame and dimension limits bound every RIFF size and offset to 32 bits.
inline bool valid_rgb(const float* rgb, std::size_t w, std::size_t h, std::size_t frames) {
    if (!rgb || !w || !h || w > 512 || h > 512 || !frames || frames > 48) return false;
    for (std::size_t i = 0; i < 3*w*h*frames; ++i)
        if (!(rgb[i] >= 0.f && rgb[i] <= 1.f)) return false;
    return true;
}

struct DibWriter {
    std::ofstream out;
    const std::uint32_t width, height, stride, bytes;

    DibWriter(const std::filesystem::path& path, std::size_t w, std::size_t h)
        : out(path, std::ios::binary), width(static_cast<std::uint32_t>(w)),
          height(static_cast<std::uint32_t>(h)), stride((3*width + 3) & ~3u),
          bytes(stride*height) {}

    void tag(const char (&s)[5]) { out.write(s, 4); }
    void le(std::uint32_t value, unsigned count = 4) {
        for (unsigned i = 0; i < count; ++i)
            out.put(static_cast<char>((value >> (8*i)) & 255u));
    }
    void info() {
        le(40); le(width); le(height); le(1, 2); le(24, 2); le(0); le(bytes);
        le(0); le(0); le(0); le(0);
    }
    void frame(const float* rgb,InputColor color=InputColor::Encoded) {
        std::array<unsigned char, 3*512> row{};
        for (auto y = height; y > 0 && out; --y) {
            const auto* src = rgb + (y-1)*width*3;
            for (std::uint32_t x = 0; x < width; ++x)
                for (unsigned c = 0; c < 3; ++c)
                    row[3*x+c] = display_byte(src[3*x+2-c],color);
            out.write(reinterpret_cast<const char*>(row.data()), stride);
        }
    }
    bool finish() { out.close(); return static_cast<bool>(out); }
};
} // namespace detail

inline bool bmp(const std::filesystem::path& file, const float* rgb, std::size_t w, std::size_t h) {
    if (!detail::valid_rgb(rgb, w, h, 1)) return false;
    detail::DibWriter d(file, w, h);
    if (!d.out) return false;
    d.out.write("BM", 2); d.le(54+d.bytes); d.le(0); d.le(54);
    d.info();
    d.frame(rgb);
    return d.finish();
}

// Shared AVI writer, including bounded streaming clips. Producer calls consume
// with a valid packed RGB block (1..48 frames). A failed producer never passes.
template<class Producer>
inline bool avi_sequence(const std::filesystem::path& file,std::size_t w,std::size_t h,
                         std::size_t frame_count,unsigned fps,Producer&& produce,InputColor color=InputColor::Encoded) {
    if (!fps || fps > 60 || !w || !h || w > 512 || h > 512 || !frame_count || frame_count > 256) return false;
    const std::size_t stride=(3*w+3)&~std::size_t(3);
    if (frame_count > (64u*1024u*1024u)/(stride*h)) return false;
    detail::DibWriter d(file, w, h);
    if (!d.out) return false;
    const auto count = static_cast<std::uint32_t>(frame_count);
    const auto chunk = 8u + d.bytes;
    const auto movie = count*chunk, index_bytes = 16u*count;
    // RIFF payload = form type, 200-byte header list, movie list and index.
    d.tag("RIFF"); d.le(4+200+12+movie+8+index_bytes); d.tag("AVI ");
    d.tag("LIST"); d.le(192); d.tag("hdrl");
    d.tag("avih"); d.le(56);
    d.le((1000000u+fps/2)/fps); d.le(chunk*fps); d.le(0); d.le(0x10); // HASINDEX
    d.le(count); d.le(0); d.le(1); d.le(d.bytes); d.le(d.width); d.le(d.height);
    d.le(0); d.le(0); d.le(0); d.le(0);

    d.tag("LIST"); d.le(116); d.tag("strl");
    d.tag("strh"); d.le(56); d.tag("vids"); d.tag("DIB ");
    d.le(0); d.le(0); d.le(0); d.le(1); d.le(fps); d.le(0); d.le(count);
    d.le(d.bytes); d.le(0xffffffffu); d.le(0);
    d.le(0); d.le(d.width, 2); d.le(d.height, 2);
    d.tag("strf"); d.le(40); d.info();

    d.tag("LIST"); d.le(4+movie); d.tag("movi");
    std::size_t emitted=0;bool failed=false;
    const auto consume=[&](const float* rgb,std::size_t frames){
        if(failed||frames>frame_count-emitted||!detail::valid_rgb(rgb,w,h,frames)){failed=true;return false;}
        for(std::size_t i=0;i<frames&&d.out;++i){d.tag("00db");d.le(d.bytes);d.frame(rgb+i*w*h*3,color);}
        if(!d.out){failed=true;return false;}emitted+=frames;return true;
    };
    if(!produce(consume)||failed||emitted!=frame_count||!d.out)return false;
    d.tag("idx1"); d.le(index_bytes);
    for (std::uint32_t i = 0; i < count; ++i) {
        // Every uncompressed frame is a key frame. Offsets start at "movi".
        d.tag("00db"); d.le(0x10); d.le(4+i*chunk); d.le(d.bytes);
    }
    return d.finish();
}
inline bool avi(const std::filesystem::path& file,const float* rgb,
                std::size_t w,std::size_t h,std::size_t frame_count,unsigned fps,InputColor color=InputColor::Encoded) {
    // Keep original bounded input validation before creating any file.
    if(!fps||fps>60||!detail::valid_rgb(rgb,w,h,frame_count))return false;
    return avi_sequence(file,w,h,frame_count,fps,[&](const auto& consume){return consume(rgb,frame_count);},color);
}
} // namespace mtb::ai::generators::formats
