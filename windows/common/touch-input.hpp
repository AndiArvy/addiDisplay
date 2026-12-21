// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include "protocol.hpp"
#include "../drivers/touch-interface.h"

namespace addi {
// Track every negotiated touch packet, even while injection is disabled.
// A switch consumes the rest of the old gesture, including its final UP.
class GestureGate {
    bool held_=false, blocked_=false;
    std::uint64_t awaiting_=0;
public:
    void switchOutput(std::uint64_t revision=0){
        blocked_=held_;
        awaiting_=revision;
    }
    // Android serializes the matching cancel after all input from the old
    // mode. Until then even a complete DOWN/UP can belong to the old mode.
    void cancel(std::uint64_t revision){
        held_=blocked_=false;
        if(revision==awaiting_)awaiting_=0;
    }
    bool awaiting() const {return awaiting_!=0;}
    bool accept(bool held,unsigned installed,unsigned requested){
        // A pending command invalidates the current injector immediately, even
        // before the capture thread has had time to replace it.
        return accept(held) && installed==requested && (requested&1u);
    }
    bool accept(bool held){
        held_=held;
        if(!blocked_)return !awaiting();
        blocked_=held;
        return false;
    }
};

// A stationary finger is a tentative tap. Commit it on lift or when a
// drag starts, so cancelling a held tap never generates a mouse click.
class PointerPress {
    bool pressed_=false;
public:
    bool needsDown(bool lifted,bool dragging) const {return !pressed_&&(lifted||dragging);}
    void down(){pressed_=true;}
    bool pressed() const {return pressed_;}
    void up(){pressed_=false;}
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
    unsigned acceptMode(const Header& h,std::span<const std::uint8_t> payload){
        if(h.type!=Type::capabilities||h.session!=session_||h.generation!=generation_||
           h.sequence<=sequence_||h.timestamp_us||h.payload_size!=1||payload.size()!=1||payload[0]>3)
            throw std::invalid_argument("Invalid touch mode request");
        sequence_=h.sequence;
        return payload[0];
    }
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
