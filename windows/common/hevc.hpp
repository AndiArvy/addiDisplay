// SPDX-FileCopyrightText: 2026 AndiArvy
// SPDX-License-Identifier: LicenseRef-addiDisplay-Proprietary
// See LICENSE for the addiDisplay proprietary terms.

#pragma once
#include <array>
#include <cstddef>
#include <span>
#include <vector>

namespace addi {
struct HevcAccessUnit {
    bool annexB=false,randomAccess=false;
    std::array<std::vector<unsigned char>,3> parameters;

    std::vector<unsigned char> configuration() const {
        std::vector<unsigned char> result;
        for(const auto& nal:parameters){
            if(nal.empty())return {};
            result.insert(result.end(),{0,0,0,1});
            result.insert(result.end(),nal.begin(),nal.end());
        }
        return result;
    }
};

inline HevcAccessUnit readHevcAnnexB(std::span<const unsigned char> bytes){
    HevcAccessUnit result;
    auto startCode=[&](std::size_t from){
        for(auto i=from+2;i<bytes.size();++i){
            if(bytes[i]==1&&bytes[i-1]==0&&bytes[i-2]==0)return i+1;
        }
        return bytes.size();
    };
    auto start=startCode(0);
    if(start<3||start>4||start+1>=bytes.size()||bytes[0]!=0)return result;
    result.annexB=true;
    while(start+1<bytes.size()){
        auto next=startCode(start);
        unsigned type=(bytes[start]>>1)&63;
        if(type>=16&&type<=23)result.randomAccess=true;
        if(type>=32&&type<=34){
            auto end=next==bytes.size()?next:next-3;
            while(end>start+2&&bytes[end-1]==0)--end;
            if(end>=start+2)result.parameters[type-32].assign(bytes.begin()+start,bytes.begin()+end);
        }
        start=next;
    }
    return result;
}
}
