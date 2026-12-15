#pragma once
#include <d3d11.h>
#include <atomic>

namespace br_carretas::mirror_shadows
{
    bool enabled();
    void set_enabled( bool on );

    // o overlay chama quando captura o device real do jogo (so existe no caminho dx11)
    void on_device_ready( ID3D11Device* device, ID3D11DeviceContext* context );
    void on_device_lost();
}
