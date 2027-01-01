#include "../Source/Core/audio_asset_importer.hpp"
#include "../Source/Core/media_timeline_audio_preview.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <vector>
using namespace mtb::audio;
static void tag(std::vector<std::uint8_t>& b,const char* s){for(int i=0;i<4;++i)b.push_back(static_cast<std::uint8_t>(s[i]));}
static void u16(std::vector<std::uint8_t>& b,unsigned v){b.push_back(v&255);b.push_back((v>>8)&255);}
static void u32(std::vector<std::uint8_t>& b,unsigned v){for(int i=0;i<4;++i)b.push_back((v>>(8*i))&255);}
static std::vector<std::uint8_t> wav(){
 std::vector<std::uint8_t>b;tag(b,"RIFF");u32(b,52);tag(b,"WAVE");tag(b,"fmt ");u32(b,16);
 u16(b,1);u16(b,2);u32(b,48000);u32(b,192000);u16(b,4);u16(b,16);
 tag(b,"data");u32(b,16);
 for(int i=0;i<4;++i){u16(b,static_cast<unsigned>(static_cast<std::int16_t>((i+1)*8192)));u16(b,static_cast<unsigned>(static_cast<std::int16_t>(-(i+1)*8192)));}
 return b;
}
// Timeline playback must distinguish WAVE 4.0 from quad, and Vorbis centre
// from right. Reject bad input before consuming ownership of the samples.
static int buffered_preview(){
 using namespace mtb::sim_make;
 AssetCatalog assets;
 MediaTimeline timeline;
 if(!assets.add({77,EngineId::Fighting,AssetKind::Audio,"Room","room.wav","",AssetState::Imported})||
    !timeline.add({10,1,77,MediaClipKind::Audio,0,1,1,{}},assets))return 40;
 MediaTimelinePlayback clock(&timeline);
 AudioMixer mixer;
 MediaTimelineAudioPreview preview(mixer);
 if(!clock.play())return 41;
 std::vector<std::uint8_t> b;
 tag(b,"RIFF");u32(b,60+24*8);tag(b,"WAVE");tag(b,"fmt ");u32(b,40);
 u16(b,0xfffe);u16(b,4);u32(b,8000);u32(b,64000);u16(b,8);u16(b,16);
 u16(b,22);u16(b,16);u32(b,0x107);u32(b,1);
 const std::uint8_t tail[]={0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
 b.insert(b.end(),tail,tail+sizeof tail);
 tag(b,"data");u32(b,24*8);
 for(unsigned i=0;i<24*4;++i)u16(b,i==34||i==64?16384:0);
 auto result=AudioAssetImporter::import_bytes("room.wav",b);
 if(!result||result.asset.metadata.channels!=4||result.asset.metadata.frame_count!=24)return 42;
 auto& clip=result.asset.decoded;
 auto copy=clip;
 if(!preview.add_asset(77,std::move(copy))||!preview.update(clock))return 43;
 if(preview.add_asset(77,std::move(clip))||clip.samples.size()!=96||clip.samples[34]!=.5f)return 44;
 float out[18]{};
 if(!mixer.mix(out,9,8000,2)||mixer.active_voices())return 45;
 const float k=std::sqrt(.5f);
 if(std::abs(out[0]-.5f*k/(1.5f+k))>1e-6f||out[0]!=out[1]||out[16]!=0||out[17]!=0)return 46;
 preview.reset();
 clip.speaker_mask=0x3f;
 if(preview.add_asset(77,std::move(clip))||clip.samples.size()!=96)return 47;
 clip.speaker_mask=0;clip.samples.back()=std::numeric_limits<float>::infinity();
 if(preview.add_asset(77,std::move(clip))||clip.samples[34]!=.5f)return 48;
 clip.samples.pop_back();
 if(preview.add_asset(77,std::move(clip))||clip.samples.size()!=95)return 49;
 clip.format.channels=6;clip.samples.assign(16*6,0);clip.vorbis_order=true;
 clip.samples[8*6+1]=.5f;clip.samples[9*6+2]=.5f;clip.samples[10*6+5]=.5f;
 if(!preview.add_asset(77,std::move(clip))||!preview.update(clock)||!mixer.mix(out,8,8000,2))return 50;
 const float g=.5f/(1.5f+2*k);
 if(std::abs(out[0]-k*g)>1e-6f||out[0]!=out[1]||out[2]!=0||
    std::abs(out[3]-g)>1e-6f||std::abs(out[4]-.5f*g)>1e-6f||out[4]!=out[5])return 51;
 return 0;
}
int main(){
 const auto bytes=wav();
 auto imported=AudioAssetImporter::import_bytes("audio/theme.WAV",bytes);
 if(!imported||imported.status!=AudioImportStatus::Imported)return 1;
 const auto& m=imported.asset.metadata;
 if(m.codec!=AudioCodec::WavPcm||m.sample_rate!=48000||m.channels!=2||m.frame_count!=4)return 2;
 if(m.duration_seconds<0.0000832||m.duration_seconds>0.0000834)return 3;
 if(!m.content_hash||m.source_name!="audio/theme.WAV")return 4;
 auto repeat=AudioAssetImporter::import_bytes("audio/theme.WAV",bytes);
 if(!repeat||repeat.asset.metadata.content_hash!=m.content_hash)return 5;
 auto unsupported=AudioAssetImporter::import_bytes("theme.flac",bytes);
 if(unsupported.status!=AudioImportStatus::InvalidData)return 6;
 if(AudioAssetImporter::import_bytes("theme.ogg",bytes).status!=AudioImportStatus::InvalidData)return 11;
 if(AudioAssetImporter::import_bytes("theme.mp3",bytes).status!=AudioImportStatus::UnsupportedFormat)return 12;
 auto bad=bytes;bad[0]='X';
 if(AudioAssetImporter::import_bytes("bad.wav",bad).status!=AudioImportStatus::InvalidData)return 7;
 if(AudioAssetImporter::import_bytes("",bytes).status!=AudioImportStatus::InvalidData)return 8;
 if(AudioAssetImporter::import_bytes("no-extension",bytes).status!=AudioImportStatus::UnsupportedFormat)return 9;
 if(AudioAssetImporter::import_bytes("oversized.wav",std::vector<std::uint8_t>(1100000,0),1).status!=AudioImportStatus::TooLarge)return 10;
 // Keep buffered import consistent with the streaming decoder.
 auto ext=bytes;
 ext[4]=76;ext[16]=40;ext[20]=0xfe;ext[21]=0xff;
 const std::uint8_t extension[]={22,0,16,0,3,0,0,0,1,0,0,0,0,0,0x10,0,0x80,0,0,0xaa,0,0x38,0x9b,0x71};
 ext.insert(ext.begin()+36,extension,extension+24);
 const auto valid=AudioAssetImporter::import_bytes("ext.wav",ext);
 if(!valid||valid.asset.decoded.samples!=imported.asset.decoded.samples)return 13;
 ext[59]^=1; // A different subformat can have the same low 16 bits as PCM.
 if(AudioAssetImporter::import_bytes("unknown.wav",ext).status!=AudioImportStatus::InvalidData)return 14;
 ext[59]^=1;
 for(auto length:{0u,21u,23u}){
  ext[36]=static_cast<std::uint8_t>(length);
  if(AudioAssetImporter::import_bytes("bad-size.wav",ext))return 15;
 }
 auto empty=bytes;empty.resize(44);empty[4]=36;empty[40]=0;
 if(AudioAssetImporter::import_bytes("empty.wav",empty))return 16;
 auto tail=bytes;tag(tail,"JUNK");u32(tail,1);tail.push_back(0);tail[4]=61;
 if(AudioAssetImporter::import_bytes("missing-pad.wav",tail))return 17;
 tail.push_back(0);tail[4]=62;
 if(!AudioAssetImporter::import_bytes("padded.wav",tail))return 18;
 ext[36]=22;
 // Valid bits can be unspecified or smaller than the PCM container.
 for(unsigned width:{0u,12u,16u,17u,256u}){
  ext[38]=static_cast<std::uint8_t>(width);
  ext[39]=static_cast<std::uint8_t>(width>>8);
  if(bool(AudioAssetImporter::import_bytes("precision.wav",ext))!=(width<=16))return 19;
 }
 auto fragment=bytes;
 for(unsigned n=1;n<=7;++n){
  fragment.push_back('X');fragment[4]=static_cast<std::uint8_t>(52+n);
  if(AudioAssetImporter::import_bytes("fragment.wav",fragment))return 20;
 }
 // Two lossless stereo blocks of synthetic constant samples at 48 kHz.
 // Keep this fixture independent of system codec availability.
 std::vector<std::uint8_t> flac{
  0x66,0x4c,0x61,0x43,0x80,0x00,0x00,0x22,0x12,0x00,0x12,0x00,0x00,0x00,
  0x0e,0x00,0x00,0x0e,0x0b,0xb8,0x02,0xf0,0x00,0x00,0x24,0x00,0x98,0x44,
  0x4b,0x1f,0x74,0x46,0x7b,0xe7,0x57,0xc0,0x0b,0xd4,0x0b,0xfc,0x7b,0x04,
  0xff,0xf8,0x5a,0x18,0x00,0xd6,0x01,0x00,0x09,0x01,0x00,0x07,0x4a,0x63,
  0xff,0xf8,0x5a,0x18,0x01,0xd1,0x01,0x00,0x09,0x01,0x00,0x07,0xdd,0x16,
 };
 const auto lossless=AudioAssetImporter::import_bytes("clip.FLAC",flac,18432);
 if(!lossless||lossless.asset.metadata.codec!=AudioCodec::Flac||
    lossless.asset.metadata.frame_count!=9216||lossless.asset.metadata.sample_rate!=48000||
    lossless.asset.metadata.channels!=2||lossless.asset.decoded.samples.size()!=18432)return 21;
 const auto& samples=lossless.asset.decoded.samples;
 for(std::size_t i=0;i<samples.size();i+=2)
  if(samples[i]!=0.25f||samples[i+1]!=-0.5f)return 22;
 // A known length must agree with the actual number of complete frames.
 auto damaged=flac;
 damaged.pop_back();
 if(AudioAssetImporter::import_bytes("short.flac",damaged))return 23;
 damaged.resize(42);
 if(AudioAssetImporter::import_bytes("empty.flac",damaged))return 24;
 damaged=flac;damaged[24]--;
 if(AudioAssetImporter::import_bytes("under.flac",damaged))return 25;
 damaged=flac;damaged[25]++;
 if(AudioAssetImporter::import_bytes("over.flac",damaged))return 26;
 auto unknown=flac;
 unknown[21]&=0xf0;
 std::fill(unknown.begin()+22,unknown.begin()+26,0);
 for(const std::vector<std::uint8_t>* input : {&flac, &unknown}){
  DecodedWav previous;
  previous.format.sample_rate=8000;
  previous.samples={0.125f};
  for(std::size_t limit:{0u,1u,2u,1024u,18430u,18431u}){
   if(decode_flac(*input,previous,limit)||previous.samples.size()!=1||
      previous.samples.front()!=0.125f||previous.format.sample_rate!=8000)return 27;
  }
  if(!decode_flac(*input,previous,18432)||previous.samples!=samples)return 28;
  if(decode_flac(damaged,previous)||previous.samples!=samples)return 29;
 }
 // Verify downstream mixer playback after import, including the block boundary.
 AudioMixer mixer;
 if(!mixer.play_from({samples.data(),9216,48000,2},4607).valid())return 30;
 float out[4]{};
 if(!mixer.mix(out,2,48000,2)||out[0]!=0.25f||out[1]!=-0.5f||
    out[2]!=0.25f||out[3]!=-0.5f)return 31;
 // Mono synthetic impulses encoded at 8 kHz. The final Ogg page is 29 bytes.
 const auto path=std::filesystem::path(__FILE__).parent_path()/"fixtures"/"import_pulses.ogg";
 std::ifstream stream(path,std::ios::binary);
 std::vector<std::uint8_t> ogg((std::istreambuf_iterator<char>(stream)),{});
 if(ogg.size()!=4290)return 32;
 const auto cue=AudioAssetImporter::import_bytes("pulse.OGA",ogg,8079);
 if(!cue||cue.asset.metadata.frame_count!=8079||cue.asset.metadata.channels!=1||
    cue.asset.metadata.sample_rate!=8000||cue.asset.metadata.codec!=AudioCodec::OggVorbis)return 33;
 if(AudioAssetImporter::import_bytes("limit.ogg",ogg,8078))return 34;
 const auto rejected=[](const std::vector<std::uint8_t>& input){
  DecodedWav previous;
  previous.samples={0.125f};previous.format.sample_rate=16000;
  return AudioAssetImporter::import_bytes("broken.ogg",input).status==AudioImportStatus::InvalidData&&
         !decode_ogg_vorbis(input,previous)&&previous.samples==std::vector<float>{0.125f}&&
         previous.format.sample_rate==16000;
 };
 AudioMixer preview;
 if(!preview.play_from({cue.asset.decoded.samples.data(),8079,8000,1},0).valid())return 40;
 float first[32]{};
 if(!preview.mix(first,32,8000,1)||!std::equal(first,first+32,cue.asset.decoded.samples.begin())||
    std::all_of(first,first+32,[](float value){return value==0.0f;}))return 41;
 auto broken=ogg;broken.pop_back();
 if(!rejected(broken))return 35;
 broken=ogg;broken.resize(ogg.size()-29);
 if(!rejected(broken))return 36;
 broken=ogg;broken[22]^=1;
 if(!rejected(broken))return 37;
 broken=ogg;broken[3000]^=1;
 if(!rejected(broken))return 38;
 broken=ogg;broken.insert(broken.end(),ogg.begin(),ogg.end());
 if(!rejected(broken))return 39;
 return buffered_preview();
}
