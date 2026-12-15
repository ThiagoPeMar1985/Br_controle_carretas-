#pragma once

#include <atomic>
#include <mutex>

namespace br_carretas
{
    extern std::atomic< bool > imgui_initialized;
    extern std::mutex br_imgui_mtx;

    class CDirectX11Hook
    {
    public:
        ~CDirectX11Hook();

        bool hook_present();
        bool unhook_present();
    };
}
