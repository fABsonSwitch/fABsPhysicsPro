#pragma once
#include "WindAudio.h"
#include "mc/client/options/IOptionRegistry.h"
#include "mc/options/option_types/Option.h"
#include <charconv>
#include <filesystem>
#include <fstream>
#include <vector>
#include <xaudio2.h>
#pragma comment(lib, "xaudio2.lib")

namespace physics_pro {
class LocalWind {
    IXAudio2* audio{};
    IXAudio2MasteringVoice* master{};
    IXAudio2SourceVoice* voice{};
    std::vector<int16_t> pcm;
    static constexpr uint32_t rate=44100, frames=2776095, slice=441;
    uint32_t cursor{};
    bool tried{};
    float factor{};
    uint64_t measured{};
    static float option(IOptionRegistry& options,OptionID key,std::string_view name) {
        std::vector<std::pair<std::string,std::string>> values;
        auto const item=options.getIfValid(key);
        if(!item || !*item) return -1.f;
        // Only serialize the individual slider in memory. Do not write options.txt.
        (*item)->save(values);
        for(auto const& [id,value]:values) if(id==name) {
            float v{};
            auto end=value.data()+value.size();
            auto const result=std::from_chars(value.data(),end,v);
            if(result.ec==std::errc{} && result.ptr==end && v>=0.f && v<=1.f) return v;
        }
        return -1.f;
    }
    bool open(std::filesystem::path const& file) {
        std::ifstream in(file,std::ios::binary);
        char id[8]{};
        if(!in.read(id,sizeof(id)) || std::string_view(id,8)!="FPPWIND1") return false;
        pcm.resize(frames);
        if(!in.read(reinterpret_cast<char*>(pcm.data()),frames*sizeof(int16_t)) ||
            in.peek()!=std::char_traits<char>::eof()) return false;
        if(FAILED(XAudio2Create(&audio)) || FAILED(audio->CreateMasteringVoice(&master))) return false;
        WAVEFORMATEX const fmt{WAVE_FORMAT_PCM,1,rate,2*rate,2,16,0};
        if(FAILED(audio->CreateSourceVoice(&voice,&fmt,0,2.f))) return false;
        return SUCCEEDED(voice->SetVolume(0.f)) && SUCCEEDED(voice->Start());
    }
    void close() {
        if(voice) voice->DestroyVoice();
        if(master) master->DestroyVoice();
        if(audio) audio->Release();
        voice=nullptr;
        master=nullptr;
        audio=nullptr;
        std::vector<int16_t>().swap(pcm);
        cursor=0;
    }
public:
    LocalWind()=default;
    LocalWind(LocalWind const&)=delete;
    LocalWind& operator=(LocalWind const&)=delete;
    void reset() {close();tried=false;measured=0;factor=0.f;}
    bool update(IOptionRegistry& options,WindCue cue,uint64_t tick) {
        if(!tried) {
            tried=true;
            auto& mod=*ll::mod::NativeMod::current();
            if(!open(mod.getConfigDir()/"wind.pcm")) {
                close();
                return false;
            }
            mod.getLogger().info("Loaded local wind, 44100 Hz mono");
        }
        if(!voice) return false;
        if(!measured || tick<measured || tick-measured>=4) {
            float const primary=option(options,OptionID::VolumeMain,"audio_main");
            float const weather=option(options,OptionID::VolumeWeather,"audio_weather");
            float const sound=options.getSoundVolume();
            if(primary<0.f || weather<0.f || !(sound>=0.f && sound<=1.f)) {
                ll::mod::NativeMod::current()->getLogger().warn(
                    "Unavailable wind mixer settings {} {} {}",primary,weather,sound);
                close();
                return false;
            }
            factor=primary*weather*sound;
            measured=tick;
        }
        if(FAILED(voice->SetVolume(cue.volume*factor)) || FAILED(voice->SetFrequencyRatio(cue.pitch))) {
            close();
            return false;
        }
        XAUDIO2_VOICE_STATE state{};
        voice->GetState(&state,XAUDIO2_VOICE_NOSAMPLESPLAYED);
        // Queue about 120 ms. A paused or stalled game cannot leave an endless loop.
        unsigned const target=unsigned(std::ceil(12*cue.pitch));
        for(unsigned i=state.BuffersQueued;i<target;++i) {
            XAUDIO2_BUFFER b{};
            uint32_t const n=std::min(slice,frames-cursor);
            b.AudioBytes=n*sizeof(int16_t);
            b.pAudioData=reinterpret_cast<BYTE const*>(pcm.data()+cursor);
            if(FAILED(voice->SubmitSourceBuffer(&b))) {close();return false;}
            cursor=(cursor+n)%frames;
        }
        return true;
    }
};
}
