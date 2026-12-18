#pragma once
#include "encoder.hpp"
#include <memory>
#include <dxgi.h>

namespace addi {
class MfEncoder {
    struct State;
    std::unique_ptr<State> state_;
public:
    MfEncoder(ID3D11Device* device,LUID adapter,UINT width,UINT height,UINT fps,UINT bitrate);
    ~MfEncoder();
    ID3D11Texture2D* texture() const;
    UINT capacity() const;
    UINT queued() const;
    UINT bitrate() const;
    bool setBitrate(UINT bitrate);
    std::vector<unsigned char> configuration() const;
    void startOutput(std::function<void(Encoder::Output&&)> handler);
    void check() const {}
    bool submit(ID3D11Texture2D* source,UINT64 timestamp,bool first,bool fresh);
    void finish();
};
}
