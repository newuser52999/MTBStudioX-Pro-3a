#pragma once
#include <cstdint>
#include <cstring>

namespace mtb::audio::wav_detail {
// The first two bytes alone cannot distinguish PCM from a different GUID.
// The subtype starts 24 bytes into WAVEFORMATEXTENSIBLE.
inline bool resolve_encoding(const std::uint8_t* fmt,std::uint64_t size,std::uint16_t& encoding){
 if(encoding!=0xfffe)return true;
 if(size<40)return false;
 // A caller need only supply the first 40 bytes. The declared extent
 // still bounds cbSize, including any private bytes after the GUID.
 const unsigned bits=unsigned(fmt[14])|(unsigned(fmt[15])<<8);
 const unsigned valid=unsigned(fmt[18])|(unsigned(fmt[19])<<8);
 if(valid>bits)return false;
 const unsigned extra=unsigned(fmt[16])|(unsigned(fmt[17])<<8);
 static constexpr std::uint8_t guid_tail[]={0,0,0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
 if(extra<22||extra+18>size||std::memcmp(fmt+26,guid_tail,sizeof(guid_tail))!=0)return false;
 encoding=static_cast<std::uint16_t>(unsigned(fmt[24])|(unsigned(fmt[25])<<8));
 return true;
}
// A complete final data chunk needs no alignment for a following header.
// Never excuse missing payload bytes or missing padding on other chunks.
inline std::uint64_t next_chunk(std::uint64_t end,std::uint64_t size,std::uint64_t riff_end,bool data){
 return data&&end==riff_end?end:end+(size&1u);
}
}
