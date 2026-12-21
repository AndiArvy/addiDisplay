// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>
#include <stdexcept>
#include <vector>

namespace addi {
constexpr std::uint32_t magic = 0x31494441; // ADI1 in little endian
constexpr std::size_t header_size = 40;
constexpr std::uint32_t max_payload = 16 * 1024 * 1024;
constexpr std::uint32_t native_touch = 1;
constexpr std::uint32_t wifi_feedback = 2;
constexpr std::uint32_t stream_metrics = 4;
constexpr std::uint32_t latency_fast = 8, latency_smooth = 16;
constexpr std::uint32_t render_feedback = 32, latency_adaptive = 64;
constexpr std::uint32_t pipeline_feedback = 128;
constexpr std::uint32_t temporary_mode = 256;
constexpr std::uint32_t quick_presets = 512, live_touch_config = 1024;
constexpr std::uint64_t live_touch_hello = 1ull << 32;
constexpr std::uint64_t shared_controls_hello = 1ull << 33;
constexpr std::uint32_t shared_controls_config = 1u << 11;
constexpr std::uint64_t touch_ack_hello = 1ull << 55;
constexpr std::uint32_t touch_ack_config = 1u << 12;
// The low two bits encode the mode. Reserve zero for legacy cancel packets.
constexpr std::uint64_t touchRevision(unsigned state){return (state>>2)+1ull;}
inline unsigned requestedPreset(std::uint64_t hello,bool enabled){
    const unsigned id=(hello>>10)&7;
    return enabled && (hello&quick_presets) && id<=((hello&shared_controls_hello)?5u:4u)?id:0;
}
inline std::uint32_t timingFeatures(std::uint64_t hello, std::uint32_t preset) {
    if (!(hello & stream_metrics)) return 0;
    if (hello & render_feedback) return stream_metrics | render_feedback | preset |
        (static_cast<std::uint32_t>(hello) & pipeline_feedback);
    return stream_metrics | (preset == latency_adaptive ? 0 : preset);
}
constexpr std::size_t max_touch_payload = 4 + 10 * 8;
enum class Type : std::uint16_t { hello=1, capabilities, touch, cancel, heartbeat, config, video, codec_config, stats, error, stop };
struct Header {
    Type type{};
    std::uint32_t payload_size{};
    std::uint64_t session{};
    std::uint32_t sequence{};
    std::uint32_t generation{};
    std::uint64_t timestamp_us{};
};
inline void put(std::span<std::uint8_t> bytes, std::size_t offset, std::uint64_t value, std::size_t count) {
    if (offset > bytes.size() || count > bytes.size()-offset) throw std::invalid_argument("short output");
    for (std::size_t i=0; i<count; ++i) bytes[offset+i]=static_cast<std::uint8_t>(value >> (i*8));
}
inline std::uint64_t get(std::span<const std::uint8_t> bytes, std::size_t offset, std::size_t count) {
    if (offset > bytes.size() || count > bytes.size()-offset) throw std::invalid_argument("truncated packet");
    std::uint64_t result=0;
    for (std::size_t i=0; i<count; ++i) result |= std::uint64_t(bytes[offset+i]) << (i*8);
    return result;
}
inline std::array<std::uint8_t,header_size> encode(const Header& h) {
    std::array<std::uint8_t,header_size> b{};
    put(b,0,magic,4); put(b,4,1,2); put(b,6,static_cast<unsigned>(h.type),2);
    put(b,8,h.payload_size,4); put(b,12,0,4); put(b,16,h.session,8);
    put(b,24,h.sequence,4); put(b,28,h.generation,4); put(b,32,h.timestamp_us,8);
    return b;
}
inline Header decode(std::span<const std::uint8_t> b) {
    if (b.size()!=header_size || get(b,0,4)!=magic || get(b,4,2)!=1 || get(b,12,4)!=0)
        throw std::invalid_argument("invalid protocol header");
    const auto type=get(b,6,2), size=get(b,8,4);
    if (type<1 || type>11 || size>max_payload) throw std::invalid_argument("invalid type/length");
    return {static_cast<Type>(type),static_cast<std::uint32_t>(size),get(b,16,8),
        static_cast<std::uint32_t>(get(b,24,4)),static_cast<std::uint32_t>(get(b,28,4)),get(b,32,8)};
}
// A new host may inherit the last control transfers on an open accessory.
// Only drain bounded receiver packets before the authenticated HELLO.
inline bool staleUsbControl(const Header& h) {
    if(h.type==Type::stop)return !h.payload_size;
    if(!h.session)return false;
    switch(h.type){
        case Type::capabilities:return h.payload_size<=1;
        case Type::cancel: case Type::heartbeat:return !h.payload_size;
        case Type::touch:return h.payload_size<=max_touch_payload;
        case Type::stats:return h.payload_size==12||h.payload_size==32||h.payload_size==44||h.payload_size==104;
        default:return false;
    }
}
inline bool decoderReady(const Header& h,std::uint64_t session) {
    return h.type==Type::capabilities && h.session==session && h.generation==1 &&
        h.sequence==1 && h.payload_size==0 && h.timestamp_us==0;
}
struct WifiFeedback {
    unsigned renderedMilliFps,arrivalDelayMs,renderGapMs;
    static constexpr std::size_t size=12;
    static constexpr std::size_t extendedSize=32;
    static constexpr std::size_t renderSize=44;
    static constexpr std::size_t pipelineSize=104;
    unsigned p95Us=0,p99Us=0,drops=0,leadUs=0,preset=0;
    std::uint64_t renderedPtsUs=0;
    unsigned renderAgeUs=0;
    unsigned configUs=0,decoderStartUs=0,firstVideoUs=0,firstRenderUs=0;
    unsigned maxGapUs=0,decodeToRenderUs=0,queueFrames=0,queueAgeUs=0,resets=0,missed=0;
    unsigned windowUs=0,inputWaitUs=0,catchupDrops=0;
    std::int32_t thermal=-1,batteryUa=INT32_MIN;
    static constexpr std::size_t payloadSize(bool extended,bool render,bool pipeline=false) {
        return pipeline ? pipelineSize : render ? renderSize : extended ? extendedSize : size;
    }
    // Subtract durations measured on each machine, never absolute timestamps.
    unsigned renderRoundTripUs(std::uint64_t elapsedUs) const {
        if (!renderAgeUs || renderedPtsUs >= elapsedUs) return 0;
        auto elapsed = elapsedUs - renderedPtsUs;
        if (elapsed <= renderAgeUs || elapsed - renderAgeUs > 10000000) return 0;
        return static_cast<unsigned>(elapsed - renderAgeUs);
    }
};
inline WifiFeedback readWifiFeedback(const Header& h,std::span<const std::uint8_t> b,
                                    std::uint64_t session,std::uint32_t previous,bool extended=false,bool render=false,bool pipeline=false){
    if(h.type!=Type::stats||h.session!=session||h.generation!=1||h.timestamp_us||h.sequence<=previous||
        (pipeline&&!render)||(render&&!extended)||h.payload_size!=b.size()||b.size()!=WifiFeedback::payloadSize(extended,render,pipeline))
        throw std::invalid_argument("Invalid Wi-Fi feedback header");
    auto fps=get(b,0,4),delay=get(b,4,4),gap=get(b,8,4);
    if(fps>240000||delay>10000||gap>10000)throw std::invalid_argument("Invalid Wi-Fi feedback values");
    WifiFeedback result{static_cast<unsigned>(fps),static_cast<unsigned>(delay),static_cast<unsigned>(gap)};
    if(extended){
        result.p95Us=static_cast<unsigned>(get(b,12,4));
        result.p99Us=static_cast<unsigned>(get(b,16,4));
        result.drops=static_cast<unsigned>(get(b,20,4));
        result.leadUs=static_cast<unsigned>(get(b,24,4));
        result.preset=static_cast<unsigned>(get(b,28,4));
        if(result.p95Us>result.p99Us||result.p99Us>10000000||result.leadUs>100000||result.preset>(render?3u:2u))
            throw std::invalid_argument("Invalid presentation statistics");
        if(render){
            result.renderedPtsUs=get(b,32,8);
            result.renderAgeUs=static_cast<unsigned>(get(b,40,4));
            if(result.renderAgeUs>1000000 || (!result.renderAgeUs && result.renderedPtsUs))
                throw std::invalid_argument("Invalid render acknowledgement");
        }
    }
    if(pipeline){
        auto field=[&](size_t offset){return static_cast<unsigned>(get(b,offset,4));};
        result.configUs=field(44);result.decoderStartUs=field(48);
        result.firstVideoUs=field(52);result.firstRenderUs=field(56);
        result.maxGapUs=field(60);result.decodeToRenderUs=field(64);
        result.queueFrames=field(68);result.queueAgeUs=field(72);
        result.resets=field(76);result.missed=field(80);
        result.windowUs=field(84);result.inputWaitUs=field(88);result.catchupDrops=field(92);
        result.thermal=static_cast<std::int32_t>(field(96));result.batteryUa=static_cast<std::int32_t>(field(100));
        if(!result.windowUs||result.queueFrames>1024||result.catchupDrops>result.drops||
           (result.firstVideoUs && result.firstVideoUs<result.configUs)||
           (result.firstRenderUs && (!result.firstVideoUs||result.firstRenderUs<result.firstVideoUs)))
            throw std::invalid_argument("Invalid pipeline statistics");
    }
    return result;
}
struct Point { double x; double y; };
inline Point normalize(double x, double y, double left, double top, double width, double height, unsigned rotation) {
    if (!std::isfinite(x)||!std::isfinite(y)||!std::isfinite(left)||!std::isfinite(top)||
        !std::isfinite(width)||!std::isfinite(height)||width<=0||height<=0||rotation>3)
        throw std::invalid_argument("invalid viewport");
    Point p{std::clamp((x-left)/width,0.0,1.0),std::clamp((y-top)/height,0.0,1.0)};
    switch(rotation) {
        case 1: return {p.y,1-p.x};
        case 2: return {1-p.x,1-p.y};
        case 3: return {1-p.y,p.x};
        default: return p;
    }
}
// Touch payload: uint16 count, uint16 reserved, then count * 8 bytes:
// uint8 slot (0..9), uint8 phase (down=1/move=2/up=3), uint16 x/y/pressure.
// Every previously active contact must be present, including stationary contacts.
class Contacts {
    std::array<bool,10> active_{};
    std::uint64_t session_{};
    std::uint32_t generation_{}, sequence_{};
public:
    void reset(std::uint64_t session, std::uint32_t generation) {
        active_.fill(false); session_=session; generation_=generation; sequence_=0;
    }
    void cancel() { active_.fill(false); }
    bool any() const { return std::any_of(active_.begin(),active_.end(),[](bool a){return a;}); }
    void accept(const Header& h, std::span<const std::uint8_t> b) {
        if (h.type!=Type::touch || h.session!=session_ || h.generation!=generation_ ||
            h.sequence<=sequence_ || b.size()!=h.payload_size || b.size()<4)
            throw std::invalid_argument("stale/invalid touch frame");
        const auto count=get(b,0,2);
        if (count>10 || get(b,2,2)!=0 || b.size()!=4+count*8) throw std::invalid_argument("invalid contacts");
        auto next=active_;
        std::array<bool,10> seen{};
        for (std::size_t i=0;i<count;++i) {
            const auto offset=4+i*8;
            const auto slot=b[offset],phase=b[offset+1];
            if (slot>=10 || seen[slot] || phase<1 || phase>3) throw std::invalid_argument("bad slot/phase");
            if ((phase==1 && active_[slot]) || (phase!=1 && !active_[slot]))
                throw std::invalid_argument("invalid contact lifecycle");
            seen[slot]=true; next[slot]=(phase!=3);
        }
        for (std::size_t i=0;i<10;++i) if (active_[i]&&!seen[i]) throw std::invalid_argument("missing active contact");
        active_=next; sequence_=h.sequence;
    }
};
}
