#pragma once
#include "protocol.hpp"
#include "../drivers/touch-interface.h"

namespace addi {
// Track every negotiated touch packet, even while injection is disabled.
// A switch consumes the rest of the old gesture, including its final UP.
class GestureGate {
    bool held_=false, blocked_=false;
public:
    void switchOutput(){blocked_=held_;}
    bool accept(bool held){
        held_=held;
        if(!blocked_)return true;
        blocked_=held;
        return false;
    }
};

class TouchInput {
    const std::uint64_t session_;
    const std::uint32_t generation_;
    std::uint32_t sequence_=0;
    Contacts contacts_;
public:
    TouchInput(std::uint64_t session,std::uint32_t generation):session_(session),generation_(generation){
        contacts_.reset(session,generation);
    }
    bool any() const {return contacts_.any();}
    AddiTouchFrame accept(const Header& header,std::span<const std::uint8_t> payload){
        if(header.session!=session_||header.generation!=generation_||header.sequence<=sequence_||
            header.payload_size!=payload.size())
            throw std::invalid_argument("Invalid touch session or sequence");
        AddiTouchFrame frame{};
        if(header.type==Type::touch){
            contacts_.accept(header,payload);
            frame.version=1;
            frame.sequence=header.sequence;
            frame.generation=header.generation;
            frame.count=static_cast<unsigned>(get(payload,0,2));
            for(std::size_t i=0;i<frame.count;++i){
                const auto offset=4+i*8;
                frame.contacts[i]={payload[offset],payload[offset+1],
                    static_cast<unsigned short>(get(payload,offset+2,2)),
                    static_cast<unsigned short>(get(payload,offset+4,2)),0};
            }
        }else{
            if(!payload.empty()||(header.type!=Type::cancel&&header.type!=Type::heartbeat))
                throw std::invalid_argument("Invalid touch control packet");
            if(header.type==Type::cancel)contacts_.cancel();
        }
        sequence_=header.sequence;
        return frame;
    }
};
}
