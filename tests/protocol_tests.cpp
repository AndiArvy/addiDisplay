#include "protocol.hpp"
#include <iostream>
#include <string>
#include <limits>
#include <functional>
int checks=0;
void check(bool ok) { ++checks; if(!ok) throw std::runtime_error("check "+std::to_string(checks)+" failed"); }
void rejects(const std::function<void()>& fn) { bool rejected=false; try{fn();}catch(const std::invalid_argument&){rejected=true;} check(rejected); }
int main() {
    try {
        addi::Header h{addi::Type::touch,12,0x1122334455667788,1,3,123456};
        auto bytes=addi::encode(h);
        check(bytes[0]=='A'&&bytes[1]=='D'&&bytes[2]=='I'&&bytes[3]=='1');
        auto decoded=addi::decode(bytes); check(decoded.session==h.session&&decoded.timestamp_us==123456);
        for(std::size_t n=0;n<addi::header_size;++n) rejects([&]{addi::decode(std::span(bytes).first(n));});
        auto bad=bytes; bad[4]=2; rejects([&]{addi::decode(bad);});
        bad=bytes; bad[12]=1; rejects([&]{addi::decode(bad);});
        bad=bytes; addi::put(bad,8,addi::max_payload+1,4); rejects([&]{addi::decode(bad);});
        bad=bytes; bad[6]=10; rejects([&]{addi::decode(bad);});
        check(addi::normalize(1600,1068,0,0,3200,2136,0).x==0.5);
        check(addi::normalize(100,50,100,50,200,100,1).y==1);
        check(addi::normalize(100,50,100,50,200,100,2).x==1);
        check(addi::normalize(100,50,100,50,200,100,3).x==1);
        check(addi::normalize(-10,500,0,0,100,100,0).y==1);
        rejects([]{addi::normalize(0,0,0,0,0,100,0);});
        rejects([]{addi::normalize(std::numeric_limits<double>::quiet_NaN(),0,0,0,100,100,0);});
        addi::Contacts contacts; contacts.reset(h.session,h.generation);
        std::vector<std::uint8_t> touch(12); addi::put(touch,0,1,2); touch[5]=1;
        contacts.accept(h,touch); check(contacts.any());
        rejects([&]{contacts.accept(h,touch);});
        ++h.sequence; rejects([&]{contacts.accept(h,touch);}); // duplicate down
        touch[5]=2; contacts.accept(h,touch);
        ++h.sequence; auto old=h; ++old.generation; rejects([&]{contacts.accept(old,touch);});
        auto truncated=touch; truncated.pop_back(); rejects([&]{contacts.accept(h,truncated);});
        touch[4]=10; rejects([&]{contacts.accept(h,touch);}); touch[4]=0;
        auto missing=h; missing.payload_size=4; std::array<std::uint8_t,4> empty{};
        rejects([&]{contacts.accept(missing,empty);});
        touch[5]=3; contacts.accept(h,touch); check(!contacts.any());
        ++h.sequence; touch[5]=1; contacts.accept(h,touch); contacts.cancel(); check(!contacts.any());
        // Ten simultaneous contacts; a malformed eleventh contact must leave state intact.
        contacts.reset(h.session,h.generation); h.sequence=1; h.payload_size=84;
        touch.assign(84,0); addi::put(touch,0,10,2);
        for(int i=0;i<10;++i){touch[4+i*8]=static_cast<std::uint8_t>(i);touch[5+i*8]=1;}
        contacts.accept(h,touch); check(contacts.any());
        ++h.sequence; touch[12]=0; rejects([&]{contacts.accept(h,touch);});
        std::cout << checks << " protocol and touch checks passed\n";
        return 0;
    } catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}
}
