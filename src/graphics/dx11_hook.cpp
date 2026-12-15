#include "dx11_hook.hpp"

#include <Windows.h>
#include <d3d11.h>
#include <d3d12.h>
#include <d3d11on12.h>
#include <dxgi1_4.h>

#include "imgui.h"

#include "core.hpp"
#include "windows/trailer_shared.hpp"
#include "mirror_shadows/mirror_shadows.hpp"
#include "hooks/function_hook.hpp"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

namespace br_carretas
{
    using D3D11CreateDeviceAndSwapChain_fnt = decltype(D3D11CreateDeviceAndSwapChain);
    using present_fn = HRESULT __stdcall( IDXGISwapChain*, UINT, UINT );
    using present1_fn = HRESULT __stdcall( IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS* );

    std::shared_ptr< CFunctionHook > present_hook = nullptr;
    std::shared_ptr< CFunctionHook > present1_hook = nullptr;

    std::atomic< bool > imgui_initialized{ false };

    ID3D11Device* device;
    ID3D11DeviceContext* device_context;
    HWND prism_hwnd;
    WNDPROC original_wndproc;

    // as cores da UI sao gravadas linearizadas - o rt precisa ser sRGB pra elas saírem certas
    DXGI_FORMAT srgb_rtv_format( DXGI_FORMAT fmt )
    {
        switch ( fmt )
        {
        case DXGI_FORMAT_R8G8B8A8_UNORM: return DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
        case DXGI_FORMAT_B8G8R8A8_UNORM: return DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
        case DXGI_FORMAT_B8G8R8X8_UNORM: return DXGI_FORMAT_B8G8R8X8_UNORM_SRGB;
        default: return fmt;
        }
    }

    ID3D11RenderTargetView* screen_rtv = nullptr;
    IDXGISwapChain* screen_rtv_chain = nullptr;
    ID3D11Device* screen_rtv_device = nullptr;

    // caminho dx12: a interface renderiza num dispositivo 11on12 amarrado ao device do jogo
    enum overlay_api : int { overlay_none, overlay_dx11, overlay_dx12 };
    overlay_api overlay_mode = overlay_none;

    ID3D12Device* dx12_device = nullptr;
    ID3D12CommandQueue* dx12_queue = nullptr;
    ID3D11Device* dx12_dev11 = nullptr;
    ID3D11DeviceContext* dx12_ctx11 = nullptr;
    ID3D11On12Device* dx12_on12 = nullptr;

    struct dx12_buf_entry { ID3D12Resource* res; ID3D11Resource* wrapped; ID3D11RenderTargetView* rtv; };
    dx12_buf_entry dx12_bufs[4] = {};
    UINT dx12_buf_count = 0;

    // filas dx12 do jogo vistas pelo gancho de ExecuteCommandLists
    using exec_cl_fn = void __stdcall( ID3D12CommandQueue*, UINT, ID3D12CommandList* const* );
    std::shared_ptr< CFunctionHook > exec_cl_hook = nullptr;

    struct dx12_seen_queue { ID3D12CommandQueue* q; ID3D12Device* dev; };
    dx12_seen_queue dx12_queues[8] = {};
    volatile LONG dx12_queue_count = 0;
    bool dx12_ecl_hook_tried = false;
    bool dx12_init_failed = false;

    LRESULT __stdcall WndProcD3D( HWND hwnd, UINT umsg, WPARAM wparam, LPARAM lparam )
    {
        if ( CCore::g_instance->on_wnd_proc( hwnd, umsg, wparam, lparam ) ) return 0;
        return CallWindowProc( original_wndproc, hwnd, umsg, wparam, lparam );
    }

    // Shared by the Present and Present1 hooks. The depth counter keeps a frame from being
    // drawn twice should one of them be implemented by calling the other.
    thread_local int present_depth = 0;

    // libera ponte 11on12 e todo backbuffer encapsulado; a fila e do jogo, nao se libera
    void dx12_overlay_shutdown()
    {
        for ( auto& e : dx12_bufs )
        {
            if ( e.rtv != nullptr ) e.rtv->Release();
            if ( e.wrapped != nullptr ) e.wrapped->Release();
            if ( e.res != nullptr ) e.res->Release();
            e = {};
        }
        dx12_buf_count = 0;
        if ( dx12_on12 != nullptr ) { dx12_on12->Release(); dx12_on12 = nullptr; }
        if ( dx12_ctx11 != nullptr ) { dx12_ctx11->Release(); dx12_ctx11 = nullptr; }
        if ( dx12_dev11 != nullptr ) { dx12_dev11->Release(); dx12_dev11 = nullptr; }
        if ( dx12_device != nullptr ) { dx12_device->Release(); dx12_device = nullptr; }
        dx12_queue = nullptr;
    }

    // registra filas direct dx12 do jogo vistas na submissao de comandos
    void record_dx12_queue( ID3D12CommandQueue* q )
    {
        const LONG n = dx12_queue_count;
        for ( LONG i = 0; i < n && i < 8; ++i ) { if ( dx12_queues[ i ].q == q ) return; }
        if ( q->GetDesc().Type != D3D12_COMMAND_LIST_TYPE_DIRECT ) return;
        const LONG slot = InterlockedIncrement( &dx12_queue_count ) - 1;
        if ( slot >= 8 ) { InterlockedExchange( &dx12_queue_count, 8 ); return; }
        ID3D12Device* dev = nullptr;
        if ( FAILED( q->GetDevice( __uuidof( ID3D12Device ), reinterpret_cast< void** >( &dev ) ) ) ) dev = nullptr;
        dx12_queues[ slot ] = { q, dev };
    }

    void __stdcall hk_exec_command_lists( ID3D12CommandQueue* queue, const UINT num_lists, ID3D12CommandList* const* lists )
    {
        record_dx12_queue( queue );
        exec_cl_hook->get_original< exec_cl_fn >()( queue, num_lists, lists );
    }

    // instala o gancho de ExecuteCommandLists via um device dx12 descartavel - so quando o jogo e dx12
    bool ensure_dx12_ecl_hook()
    {
        if ( dx12_ecl_hook_tried ) return exec_cl_hook != nullptr;
        dx12_ecl_hook_tried = true;
        const HMODULE d3d12_module = GetModuleHandle( L"d3d12.dll" ) != nullptr
            ? GetModuleHandle( L"d3d12.dll" ) : LoadLibrary( L"d3d12.dll" );
        const auto create12 = d3d12_module != nullptr
            ? reinterpret_cast< decltype( D3D12CreateDevice )* >( GetProcAddress( d3d12_module, "D3D12CreateDevice" ) )
            : nullptr;
        ID3D12Device* dummy_dev = nullptr;
        ID3D12CommandQueue* dummy_q = nullptr;
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if ( create12 != nullptr &&
             SUCCEEDED( create12( nullptr, D3D_FEATURE_LEVEL_11_0, __uuidof( ID3D12Device ), reinterpret_cast< void** >( &dummy_dev ) ) ) &&
             SUCCEEDED( dummy_dev->CreateCommandQueue( &qd, __uuidof( ID3D12CommandQueue ), reinterpret_cast< void** >( &dummy_q ) ) ) )
        {
            exec_cl_hook = CCore::g_instance->get_hooks_manager()->register_function_hook(
                "dx12::execute_command_lists",
                ( *reinterpret_cast< uint64_t** >( dummy_q ) )[ 10 ],
                reinterpret_cast< uint64_t >( &hk_exec_command_lists )
            );
            if ( exec_cl_hook->hook() != CHook::HOOKED )
            {
                CCore::g_instance->warning( "dx12: hook de ExecuteCommandLists falhou" );
                exec_cl_hook = nullptr;
            }
        }
        if ( dummy_q != nullptr ) dummy_q->Release();
        if ( dummy_dev != nullptr ) dummy_dev->Release();
        return exec_cl_hook != nullptr;
    }

    // cria o dispositivo 11on12 sobre a fila do jogo - desenho entra ordenado na fila dele
    bool dx12_overlay_init( ID3D12Device* d12dev, ID3D12CommandQueue* game_queue )
    {
        const HMODULE d3d11_module = GetModuleHandle( L"d3d11.dll" );
        const auto create_11on12 = d3d11_module != nullptr
            ? reinterpret_cast< decltype( D3D11On12CreateDevice )* >( GetProcAddress( d3d11_module, "D3D11On12CreateDevice" ) )
            : nullptr;
        const D3D_FEATURE_LEVEL levels[1] = { D3D_FEATURE_LEVEL_11_0 };
        IUnknown* const queues[1] = { game_queue };
        const bool ok = create_11on12 != nullptr &&
            SUCCEEDED( create_11on12( d12dev, D3D11_CREATE_DEVICE_BGRA_SUPPORT | D3D11_CREATE_DEVICE_SINGLETHREADED,
                levels, 1, queues, 1, 0, &dx12_dev11, &dx12_ctx11, nullptr ) ) &&
            SUCCEEDED( dx12_dev11->QueryInterface( __uuidof( ID3D11On12Device ), reinterpret_cast< void** >( &dx12_on12 ) ) );
        if ( !ok )
        {
            dx12_overlay_shutdown();
            return false;
        }
        dx12_device = d12dev;
        dx12_queue = game_queue;
        device = dx12_dev11;
        device_context = dx12_ctx11;
        return true;
    }

    // desenha um frame no backbuffer dx12 encapsulado, submetido na fila do jogo
    void dx12_draw( IDXGISwapChain* swap_chain )
    {
        IDXGISwapChain3* sc3 = nullptr;
        ID3D12Resource* bb = nullptr;
        static bool dx12_fail_logged = false;
        if ( FAILED( swap_chain->QueryInterface( __uuidof( IDXGISwapChain3 ), reinterpret_cast< void** >( &sc3 ) ) ) ||
             FAILED( swap_chain->GetBuffer( sc3->GetCurrentBackBufferIndex(), __uuidof( ID3D12Resource ), reinterpret_cast< void** >( &bb ) ) ) ||
             bb == nullptr )
        {
            if ( sc3 != nullptr ) sc3->Release();
            if ( bb != nullptr ) bb->Release();
            if ( !dx12_fail_logged ) { dx12_fail_logged = true; CCore::g_instance->warning( "dx12: backbuffer indisponivel" ); }
            return;
        }
        sc3->Release();

        dx12_buf_entry* slot = nullptr;
        for ( auto& e : dx12_bufs ) { if ( e.res == bb ) { slot = &e; break; } }
        if ( slot == nullptr )
        {
            auto& e = dx12_bufs[ dx12_buf_count < 4 ? dx12_buf_count++ : 0 ];
            if ( e.rtv != nullptr ) e.rtv->Release();
            if ( e.wrapped != nullptr ) e.wrapped->Release();
            if ( e.res != nullptr ) e.res->Release();
            e = {};
            const D3D11_RESOURCE_FLAGS flags11{ D3D11_BIND_RENDER_TARGET, 0, 0 };
            HRESULT wrap_hr = dx12_on12->CreateWrappedResource( bb, &flags11,
                    D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT,
                    __uuidof( ID3D11Resource ), reinterpret_cast< void** >( &e.wrapped ) );
            if ( SUCCEEDED( wrap_hr ) )
            {
                D3D11_RENDER_TARGET_VIEW_DESC rtvd = {};
                rtvd.Format = srgb_rtv_format( bb->GetDesc().Format );
                rtvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                wrap_hr = dx12_dev11->CreateRenderTargetView( e.wrapped, &rtvd, &e.rtv );
                if ( FAILED( wrap_hr ) )
                    wrap_hr = dx12_dev11->CreateRenderTargetView( e.wrapped, nullptr, &e.rtv );
            }
            if ( FAILED( wrap_hr ) )
            {
                if ( e.wrapped != nullptr ) { e.wrapped->Release(); e.wrapped = nullptr; }
                bb->Release();
                if ( !dx12_fail_logged ) { dx12_fail_logged = true; CCore::g_instance->warning( "dx12: wrap/rtv do backbuffer falhou" ); }
                return;
            }
            e.res = bb;
            e.res->AddRef();
            slot = &e;
        }
        bb->Release();

        dx12_on12->AcquireWrappedResources( &slot->wrapped, 1 );
        dx12_ctx11->OMSetRenderTargets( 1, &slot->rtv, nullptr );
        CCore::g_instance->render();
        dx12_on12->ReleaseWrappedResources( &slot->wrapped, 1 );
        dx12_ctx11->Flush();
    }

    // contexto imgui, backends e wndproc - igual nos dois caminhos de render
    void overlay_imgui_init( IDXGISwapChain* swap_chain )
    {
        ImGui::CreateContext();
        // fonte levemente maior para 4K (default 13px -> ~16px)
        ImGui::GetIO().FontGlobalScale = 1.25f;
        DXGI_SWAP_CHAIN_DESC desc;
        swap_chain->GetDesc( &desc );
        prism_hwnd = desc.OutputWindow;
        ImGui_ImplWin32_Init( prism_hwnd );
        ImGui_ImplDX11_Init( device, device_context );
        ImGui_ImplDX11_CreateDeviceObjects();
        original_wndproc = reinterpret_cast< WNDPROC >(
            SetWindowLongPtr( prism_hwnd, GWLP_WNDPROC, reinterpret_cast< LONG_PTR >( WndProcD3D ) ) );
        imgui_initialized = true;
    }

    void on_present( IDXGISwapChain* swap_chain )
    {
        if ( present_depth++ != 0 )
        {
            return;
        }

        if ( !imgui_initialized )
        {
            if ( SUCCEEDED( swap_chain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device)) ) )
            {
                device->GetImmediateContext( &device_context );
                overlay_imgui_init( swap_chain );
                overlay_mode = overlay_dx11;
                mirror_shadows::on_device_ready( device, device_context );
                CCore::g_instance->info( "Present hook is live, overlay initialized" );
            }
            else if ( !dx12_init_failed )
            {
                ID3D12Device* d12 = nullptr;
                ID3D12CommandQueue* game_q = nullptr;
                if ( SUCCEEDED( swap_chain->GetDevice( __uuidof( ID3D12Device ), reinterpret_cast< void** >( &d12 ) ) ) &&
                     d12 != nullptr && ensure_dx12_ecl_hook() )
                {
                    for ( UINT i = 0; i < static_cast< UINT >( dx12_queue_count ) && i < 8; ++i )
                    {
                        if ( dx12_queues[ i ].dev == d12 ) { game_q = dx12_queues[ i ].q; break; }
                    }
                }
                if ( game_q != nullptr && dx12_overlay_init( d12, game_q ) )
                {
                    overlay_imgui_init( swap_chain );
                    overlay_mode = overlay_dx12;
                    CCore::g_instance->info( "Present hook is live, overlay initialized via 11on12 (dx12)" );
                }
                else
                {
                    if ( game_q != nullptr )
                    {
                        dx12_init_failed = true;
                        CCore::g_instance->warning( "dx12: ponte 11on12 falhou - overlay desativado" );
                    }
                    if ( d12 != nullptr ) d12->Release();
                }
            }
        }
        else if ( overlay_mode == overlay_dx12 )
        {
            ID3D12Device* cur12 = nullptr;
            if ( SUCCEEDED( swap_chain->GetDevice( __uuidof( ID3D12Device ), reinterpret_cast< void** >( &cur12 ) ) ) &&
                 cur12 != nullptr && cur12 != dx12_device )
            {
                std::lock_guard< std::mutex > imgui_lk( br_imgui_mtx );
                ImGui_ImplDX11_Shutdown();
                ImGui_ImplWin32_Shutdown();
                device = nullptr;
                device_context = nullptr;
                dx12_overlay_shutdown();
                imgui_initialized = false;
                overlay_mode = overlay_none;
                CCore::g_instance->info( "Game dx12 device changed, overlay re-initializing" );
            }
            if ( cur12 != nullptr ) cur12->Release();
        }
        else
        {
            // the game can recreate its device/swapchain on resolution change,
            // alt+tab out of exclusive fullscreen, etc. - drawing with the stale
            // device shows up as the overlay flickering, so re-init on change
            ID3D11Device* current_device = nullptr;
            if ( SUCCEEDED( swap_chain->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&current_device)) )
                && current_device != nullptr && current_device != device )
            {
                std::lock_guard< std::mutex > imgui_lk( br_imgui_mtx );
                ImGui_ImplDX11_Shutdown();
                ImGui_ImplWin32_Shutdown();
                mirror_shadows::on_device_lost();

                ID3D11Device* old_device = device;
                ID3D11DeviceContext* old_context = device_context;
                device = current_device;
                device->GetImmediateContext( &device_context );
                if ( old_context != nullptr ) old_context->Release();
                if ( old_device != nullptr ) old_device->Release();

                DXGI_SWAP_CHAIN_DESC desc;
                swap_chain->GetDesc( &desc );
                HWND new_hwnd = desc.OutputWindow;

                ImGui_ImplWin32_Init( new_hwnd );
                ImGui_ImplDX11_Init( device, device_context );
                ImGui_ImplDX11_CreateDeviceObjects();

                // re-hook the window proc only if the window is new or our hook
                // was lost - storing WndProcD3D itself as "original" would recurse
                if ( new_hwnd != prism_hwnd
                    || GetWindowLongPtr( new_hwnd, GWLP_WNDPROC ) != reinterpret_cast< LONG_PTR >( WndProcD3D ) )
                {
                    WNDPROC prev = reinterpret_cast< WNDPROC >(
                        SetWindowLongPtr( new_hwnd, GWLP_WNDPROC, reinterpret_cast< LONG_PTR >( WndProcD3D ) )
                    );
                    if ( prev != WndProcD3D ) original_wndproc = prev;
                }
                prism_hwnd = new_hwnd;
                mirror_shadows::on_device_ready( device, device_context );
                CCore::g_instance->info( "Game device changed, overlay re-initialized" );
            }
            else if ( current_device != nullptr )
            {
                current_device->Release();
            }
        }

        // not a D3D11 swapchain otherwise, nothing to draw with
        if ( imgui_initialized )
        {
            if ( overlay_mode == overlay_dx12 )
            {
                dx12_draw( swap_chain );
                return;
            }
            static bool prev_rt_logged = false;
            if ( screen_rtv_chain != swap_chain || screen_rtv_device != device )
            {
                if ( screen_rtv != nullptr ) screen_rtv->Release();
                screen_rtv = nullptr;
                screen_rtv_chain = nullptr;
                screen_rtv_device = nullptr;
                prev_rt_logged = false;
                ID3D11Texture2D* backbuffer = nullptr;
                if ( SUCCEEDED( swap_chain->GetBuffer( 0, __uuidof( ID3D11Texture2D ), reinterpret_cast< void** >( &backbuffer ) ) ) &&
                     backbuffer != nullptr )
                {
                    D3D11_TEXTURE2D_DESC bb_desc = {};
                    backbuffer->GetDesc( &bb_desc );
                    D3D11_RENDER_TARGET_VIEW_DESC rtvd = {};
                    rtvd.Format = srgb_rtv_format( bb_desc.Format );
                    rtvd.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D;
                    HRESULT rtv_hr = device->CreateRenderTargetView( backbuffer, &rtvd, &screen_rtv );
                    if ( FAILED( rtv_hr ) )
                        rtv_hr = device->CreateRenderTargetView( backbuffer, nullptr, &screen_rtv );
                    if ( SUCCEEDED( rtv_hr ) )
                    {
                        screen_rtv_chain = swap_chain;
                        screen_rtv_device = device;
                        DXGI_SWAP_CHAIN_DESC sc_desc;
                        swap_chain->GetDesc( &sc_desc );
                        CCore::g_instance->info( "overlay: rtv ok chain={:p} buf={}x{} hwnd={:p}",
                            static_cast< void* >( swap_chain ),
                            sc_desc.BufferDesc.Width, sc_desc.BufferDesc.Height,
                            static_cast< void* >( sc_desc.OutputWindow ) );
                    }
                    else
                    {
                        CCore::g_instance->warning( "overlay: CreateRenderTargetView falhou - desenho sem rt fixo" );
                    }
                    backbuffer->Release();
                }
                else
                {
                    CCore::g_instance->warning( "overlay: GetBuffer falhou - desenho sem rt fixo" );
                }
            }
            if ( screen_rtv != nullptr )
            {
                ID3D11RenderTargetView* prev_rtv = nullptr;
                ID3D11DepthStencilView* prev_dsv = nullptr;
                device_context->OMGetRenderTargets( 1, &prev_rtv, &prev_dsv );
                if ( !prev_rt_logged )
                {
                    prev_rt_logged = true;
                    CCore::g_instance->info( "overlay: rt que o jogo deixou ligado={:p} (nosso={:p})",
                        static_cast< void* >( prev_rtv ), static_cast< void* >( screen_rtv ) );
                }
                device_context->OMSetRenderTargets( 1, &screen_rtv, nullptr );
                CCore::g_instance->render();
                device_context->OMSetRenderTargets( 1, &prev_rtv, prev_dsv );
                if ( prev_rtv != nullptr ) prev_rtv->Release();
                if ( prev_dsv != nullptr ) prev_dsv->Release();
            }
            else
            {
                CCore::g_instance->render();
            }
        }
    }

    // medidor de frame: gap entrada-a-entrada (producao) vs tempo dentro do Present (entrega)
    HRESULT hk_present( IDXGISwapChain* swap_chain, const UINT sync_interval, const UINT flags )
    {
        const bool outer = ( present_depth == 0 );
        const uint64_t t0 = __rdtsc();
        static uint64_t prev = 0;
        if ( outer )
        {
            if ( prev != 0 ) pp_gap_tsc += t0 - prev;
            prev = t0;
        }
        on_present( swap_chain );
        const uint64_t tin = __rdtsc();
        const auto hr = present_hook->get_original< present_fn >()( swap_chain, sync_interval, flags );
        if ( outer )
        {
            pp_in_tsc += __rdtsc() - tin;
            ++pp_count;
        }
        --present_depth;
        return hr;
    }

    HRESULT hk_present1( IDXGISwapChain1* swap_chain, const UINT sync_interval, const UINT flags, const DXGI_PRESENT_PARAMETERS* params )
    {
        const bool outer = ( present_depth == 0 );
        const uint64_t t0 = __rdtsc();
        static uint64_t prev = 0;
        if ( outer )
        {
            if ( prev != 0 ) pp_gap_tsc += t0 - prev;
            prev = t0;
        }
        on_present( swap_chain );
        const uint64_t tin = __rdtsc();
        const auto hr = present1_hook->get_original< present1_fn >()( swap_chain, sync_interval, flags, params );
        if ( outer )
        {
            pp_in_tsc += __rdtsc() - tin;
            ++pp_count;
        }
        --present_depth;
        return hr;
    }


    CDirectX11Hook::~CDirectX11Hook()
    {
        this->unhook_present();
    }

    bool CDirectX11Hook::hook_present()
    {
        const HMODULE d3d11_module = GetModuleHandle( L"d3d11.dll" );
        if ( d3d11_module == nullptr )
        {
            CCore::g_instance->error( "Could not get dx11 module" );
            return false;
        }

        WNDCLASSEX window_class{ 0 };
        window_class.cbSize = sizeof( WNDCLASSEX );
        window_class.lpfnWndProc = DefWindowProc;
        window_class.hInstance = GetModuleHandle( nullptr );
        window_class.lpszClassName = L"dummy_hook_window";
        if ( !RegisterClassEx( &window_class ) )
        {
            CCore::g_instance->error( "Could not register window class" );
            return false;
        }

        const HWND hwnd = CreateWindow( window_class.lpszClassName, L"directx_hook_window", WS_OVERLAPPEDWINDOW, 0, 0, 100, 100, NULL, NULL, window_class.hInstance, NULL );
        if ( hwnd == nullptr )
        {
            UnregisterClass( window_class.lpszClassName, window_class.hInstance );
            CCore::g_instance->error( "Could not create window" );
            return false;
        }

        DXGI_SWAP_CHAIN_DESC swap_chain_desc{ 0 };
        swap_chain_desc.BufferCount = 1;
        swap_chain_desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        swap_chain_desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        swap_chain_desc.OutputWindow = hwnd;
        swap_chain_desc.SampleDesc.Count = 1;
        swap_chain_desc.BufferDesc.ScanlineOrdering = DXGI_MODE_SCANLINE_ORDER_UNSPECIFIED;
        swap_chain_desc.BufferDesc.Scaling = DXGI_MODE_SCALING_UNSPECIFIED;
        swap_chain_desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        swap_chain_desc.Windowed = 1;

        constexpr D3D_FEATURE_LEVEL feature_levels[ ] = { D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_11_0 };
        D3D_FEATURE_LEVEL feature_level;

        IDXGISwapChain* dummy_swap_chain = nullptr;
        ID3D11Device* dummy_device = nullptr;
        ID3D11DeviceContext* dummy_context = nullptr;

        const auto D3D11CreateDeviceAndSwapChain_address = GetProcAddress( d3d11_module, "D3D11CreateDeviceAndSwapChain" );

        if ( D3D11CreateDeviceAndSwapChain_address == nullptr )
        {
            DestroyWindow( hwnd );
            UnregisterClass( window_class.lpszClassName, window_class.hInstance );
            CCore::g_instance->error( "Could not find the D3D11CreateDeviceAndSwapChain function" );
            return false;
        }

        const auto d3d11_create_device_and_swap_chain = reinterpret_cast< D3D11CreateDeviceAndSwapChain_fnt* >( D3D11CreateDeviceAndSwapChain_address );

        const auto hr = d3d11_create_device_and_swap_chain( nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, feature_levels, 2, D3D11_SDK_VERSION, &swap_chain_desc, &dummy_swap_chain, &dummy_device, &feature_level, &dummy_context );

        if ( FAILED( hr ) )
        {
            DestroyWindow( hwnd );
            UnregisterClass( window_class.lpszClassName, window_class.hInstance );
            CCore::g_instance->error( "Could not create dx11 device and swap chain (hresult = 0x{:x})", static_cast< uint32_t >( hr ) );
            return false;
        }

        // Inline-hook the Present function itself rather than swapping the pointer in the dummy's vtable:
        // the game's swapchain (flip model, allow-tearing) can use a different vtable than this
        // legacy-blt dummy, in which case a vtable swap never gets called.
        present_hook = CCore::g_instance->get_hooks_manager()->register_function_hook(
            "dx11::present",
            ( *reinterpret_cast< uint64_t** >( dummy_swap_chain ) )[ 8 ],
            reinterpret_cast< uint64_t >( &hk_present )
        );

        if ( present_hook->hook() != CHook::HOOKED )
        {
            CCore::g_instance->error( "Could not hook dx11::present" );
            return false;
        }

        // Flip-model swapchains may be presented through IDXGISwapChain1::Present1 (vtable slot 22) instead.
        // Optional: Present alone still covers games that never call it.
        IDXGISwapChain1* dummy_swap_chain1 = nullptr;
        if ( SUCCEEDED( dummy_swap_chain->QueryInterface( __uuidof(IDXGISwapChain1), reinterpret_cast<void**>(&dummy_swap_chain1) ) ) )
        {
            present1_hook = CCore::g_instance->get_hooks_manager()->register_function_hook(
                "dx11::present1",
                ( *reinterpret_cast< uint64_t** >( dummy_swap_chain1 ) )[ 22 ],
                reinterpret_cast< uint64_t >( &hk_present1 )
            );
            if ( present1_hook->hook() != CHook::HOOKED )
            {
                CCore::g_instance->error( "Could not hook dx11::present1" );
            }
            dummy_swap_chain1->Release();
        }

        dummy_swap_chain->Release();
        dummy_device->Release();
        dummy_context->Release();
        DestroyWindow( hwnd );
        UnregisterClass( window_class.lpszClassName, window_class.hInstance );
        return true;
    }

    bool CDirectX11Hook::unhook_present()
    {
        SetWindowLongPtr( prism_hwnd, GWLP_WNDPROC, reinterpret_cast< LONG_PTR >( original_wndproc ) );
        if ( overlay_mode == overlay_dx12 )
        {
            dx12_overlay_shutdown();
            device = nullptr;
            device_context = nullptr;
            overlay_mode = overlay_none;
        }
        if ( exec_cl_hook != nullptr )
        {
            exec_cl_hook->unhook();
            exec_cl_hook = nullptr;
        }
        for ( UINT i = 0; i < static_cast< UINT >( dx12_queue_count ) && i < 8; ++i )
        {
            if ( dx12_queues[ i ].dev != nullptr ) dx12_queues[ i ].dev->Release();
            dx12_queues[ i ] = {};
        }
        dx12_queue_count = 0;
        if ( screen_rtv != nullptr )
        {
            screen_rtv->Release();
            screen_rtv = nullptr;
            screen_rtv_chain = nullptr;
            screen_rtv_device = nullptr;
        }

        if ( present1_hook != nullptr )
        {
            present1_hook->unhook();
        }
        return present_hook->unhook() == CHook::CREATED;
    }
}
