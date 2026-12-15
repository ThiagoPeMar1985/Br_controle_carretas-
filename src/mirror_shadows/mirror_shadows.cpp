#include "mirror_shadows.hpp"

#include <d3dcompiler.h>
#pragma comment(lib, "d3dcompiler")

#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>

#include "../core.hpp"
#include "../hooks/function_hook.hpp"
#include "../settings/settings.hpp"

namespace br_carretas::mirror_shadows
{
    namespace
    {
        // slots da vtable: ID3D11Device::CreatePixelShader, e no contexto
        // PSSetShader / OMSetRenderTargets(+UAV) / DrawIndexed / Draw
        constexpr int slot_create_ps = 15;
        constexpr int slot_ps_set_shader = 9;
        constexpr int slot_ps_set_srv = 8;
        constexpr int slot_ps_set_cb = 16;
        constexpr int slot_ps_set_cb1 = 120;
        constexpr int slot_update_sub = 48;
        constexpr int slot_update_sub1 = 113;
        constexpr int slot_om_set_rt = 33;
        constexpr int slot_om_set_rt_uav = 34;
        constexpr int slot_draw_indexed = 12;
        constexpr int slot_draw = 13;

        using create_ps_fn = HRESULT __stdcall( ID3D11Device*, const void*, SIZE_T,
                                                ID3D11ClassLinkage*, ID3D11PixelShader** );
        using ps_set_fn = void __stdcall( ID3D11DeviceContext*, ID3D11PixelShader*,
                                          ID3D11ClassInstance* const*, UINT );
        using ps_srv_fn = void __stdcall( ID3D11DeviceContext*, UINT, UINT,
                                          ID3D11ShaderResourceView* const* );
        using ps_cb_fn = void __stdcall( ID3D11DeviceContext*, UINT, UINT,
                                         ID3D11Buffer* const* );
        using ps_cb1_fn = void __stdcall( ID3D11DeviceContext*, UINT, UINT,
                                          ID3D11Buffer* const*, const UINT*, const UINT* );
        using om_set_rt_fn = void __stdcall( ID3D11DeviceContext*, UINT,
                                             ID3D11RenderTargetView* const*,
                                             ID3D11DepthStencilView* );
        using om_set_rt_uav_fn = void __stdcall( ID3D11DeviceContext*, UINT,
                                                 ID3D11RenderTargetView* const*,
                                                 ID3D11DepthStencilView*,
                                                 UINT, UINT,
                                                 ID3D11UnorderedAccessView* const*,
                                                 const UINT* );
        using draw_indexed_fn = void __stdcall( ID3D11DeviceContext*, UINT, UINT, INT );
        using draw_fn = void __stdcall( ID3D11DeviceContext*, UINT, UINT );
        using update_sub_fn = void __stdcall( ID3D11DeviceContext*, ID3D11Resource*, UINT,
                                              const D3D11_BOX*, const void*, UINT, UINT );
        using update_sub1_fn = void __stdcall( ID3D11DeviceContext*, ID3D11Resource*, UINT,
                                               const D3D11_BOX*, const void*, UINT, UINT,
                                               UINT );

        std::shared_ptr< CFunctionHook > hk_create_ps, hk_ps_set, hk_ps_srv, hk_ps_cb,
            hk_ps_cb1, hk_om_rt, hk_om_rt_uav, hk_draw_i_hk, hk_draw_hk,
            hk_upd_sub, hk_upd_sub1;

        // os hooks chamam estes ponteiros crus - nunca o objeto do hook, entao
        // desligar/religar o sistema nao invalida nada no meio de uma chamada
        create_ps_fn* orig_create_ps = nullptr;
        ps_set_fn* orig_ps_set = nullptr;
        ps_srv_fn* orig_ps_srv = nullptr;
        ps_cb_fn* orig_ps_cb = nullptr;
        ps_cb1_fn* orig_ps_cb1 = nullptr;
        om_set_rt_fn* orig_om_rt = nullptr;
        om_set_rt_uav_fn* orig_om_rt_uav = nullptr;
        draw_indexed_fn* orig_draw_i = nullptr;
        draw_fn* orig_draw = nullptr;
        update_sub_fn* orig_update_sub = nullptr;
        update_sub1_fn* orig_update_sub1 = nullptr;

        std::atomic< bool > ms_enabled{ false };
        std::atomic< bool > ms_hooks_done{ false };
        ID3D11Device* ms_device = nullptr;
        ID3D11DeviceContext* ms_context = nullptr;
        std::mutex ms_mtx;

        std::unordered_map< ID3D11PixelShader*, uint64_t > ms_shader_hash;
        std::unordered_map< ID3D11RenderTargetView*, int > ms_rtv_kind;
        std::unordered_map< ID3D11RenderTargetView*, uint64_t > ms_rtv_dims;
        std::unordered_set< uint64_t > ms_rtv_sizes_seen;
        std::unordered_map< ID3D11ShaderResourceView*, bool > ms_srv_is_depth;
        std::unordered_map< ID3D11ShaderResourceView*, uint64_t > ms_srv_dims;
        std::unordered_map< uint64_t, int > ms_depth_srv_views;
        std::unordered_set< uint64_t > ms_dsv_sizes_seen;
        ID3D11Buffer* ms_ps_cb[ 8 ] = {};
        ID3D11Buffer* ms_staging = nullptr;
        UINT ms_staging_size = 0;
        DWORD ms_last_sun_dump = 0;
        std::atomic< uint64_t > ms_cb_binds{ 0 }, ms_cb1_binds{ 0 };

        enum view_kind : int { view_unknown = 0, view_depth_only = 1, view_main = 2,
                               view_mirror = 3, view_aux = 4 };

        ID3D11PixelShader* ms_bound_ps = nullptr;
        int ms_cur_view = view_unknown;
        uint32_t ms_main_area = 0;
        uint32_t ms_last_rtv_w = 0, ms_last_rtv_h = 0;

        std::atomic< uint64_t > ms_draws{ 0 }, ms_mirror_draws{ 0 }, ms_ps_made{ 0 };

        // ===== passe de sombreamento =====
        // vs = triangulo fullscreen por SV_VertexID; ps reconstrui o mundo pelo
        // depth do espelho, transforma pra espaco do shadow map e escurece via alpha
        constexpr const char* k_vs_src = R"(
struct VsOut { float4 pos : SV_POSITION; };
VsOut main(uint id : SV_VertexID)
{
    VsOut o;
    o.pos = float4((id == 2) ? 3.f : -1.f, (id == 1) ? 3.f : -1.f, 0.f, 1.f);
    return o;
})";

        constexpr const char* k_ps_src = R"(
Texture2D<float> mirrorDepth : register(t0);
Texture2D<float> sunShadow   : register(t1);
SamplerState smpPoint : register(s0);
cbuffer Mats : register(b0)
{
    float4x4 mirrorVP;
    float4x4 sunMat;
};
float4x4 mat_inverse(float4x4 m)
{
    float n11=m[0][0],n12=m[1][0],n13=m[2][0],n14=m[3][0];
    float n21=m[0][1],n22=m[1][1],n23=m[2][1],n24=m[3][1];
    float n31=m[0][2],n32=m[1][2],n33=m[2][2],n34=m[3][2];
    float n41=m[0][3],n42=m[1][3],n43=m[2][3],n44=m[3][3];
    float t11=n23*n34*n42-n24*n33*n42+n24*n32*n43-n22*n34*n43-n23*n32*n44+n22*n33*n44;
    float t12=n14*n33*n42-n13*n34*n42-n14*n32*n43+n12*n34*n43+n13*n32*n44-n12*n33*n44;
    float t13=n13*n24*n42-n14*n23*n42+n14*n22*n43-n12*n24*n43-n13*n22*n44+n12*n23*n44;
    float t14=n14*n23*n32-n13*n24*n32-n14*n22*n33+n12*n24*n33+n13*n22*n34-n12*n23*n34;
    float det=n11*t11+n21*t12+n31*t13+n41*t14;
    float idet=1.0f/det;
    float4x4 ret;
    ret[0][0]=t11*idet;
    ret[0][1]=(n24*n33*n41-n23*n34*n41-n24*n31*n43+n21*n34*n43+n23*n31*n44-n21*n33*n44)*idet;
    ret[0][2]=(n22*n34*n41-n24*n32*n41+n24*n31*n42-n21*n34*n42-n22*n31*n44+n21*n32*n44)*idet;
    ret[0][3]=(n23*n32*n41-n22*n33*n41-n23*n31*n42+n21*n33*n42+n22*n31*n43-n21*n32*n43)*idet;
    ret[1][0]=t12*idet;
    ret[1][1]=(n13*n34*n41-n14*n33*n41+n14*n31*n43-n11*n34*n43-n13*n31*n44+n11*n33*n44)*idet;
    ret[1][2]=(n14*n32*n41-n12*n34*n41-n14*n31*n42+n11*n34*n42+n12*n31*n44-n11*n32*n44)*idet;
    ret[1][3]=(n12*n33*n41-n13*n32*n41+n13*n31*n42-n11*n33*n42-n12*n31*n43+n11*n32*n43)*idet;
    ret[2][0]=t13*idet;
    ret[2][1]=(n14*n23*n41-n13*n24*n41-n14*n21*n43+n11*n24*n43+n13*n21*n44-n11*n23*n44)*idet;
    ret[2][2]=(n12*n24*n41-n14*n22*n41+n14*n21*n42-n11*n24*n42-n12*n21*n44+n11*n22*n44)*idet;
    ret[2][3]=(n13*n22*n41-n12*n23*n41-n13*n21*n42+n11*n23*n42+n12*n21*n43-n11*n22*n43)*idet;
    ret[3][0]=t14*idet;
    ret[3][1]=(n13*n24*n31-n14*n23*n31+n14*n21*n33-n11*n24*n33-n13*n21*n34+n11*n23*n34)*idet;
    ret[3][2]=(n14*n22*n31-n12*n24*n31-n14*n21*n32+n11*n24*n32+n12*n21*n34-n11*n22*n34)*idet;
    ret[3][3]=(n12*n23*n31-n13*n22*n31+n13*n21*n32-n11*n23*n32-n12*n21*n33+n11*n22*n33)*idet;
    return ret;
}
float4 main(float4 pos : SV_POSITION) : SV_TARGET
{
    uint2 px = uint2(pos.xy);
    float d = mirrorDepth.Load(int3(px, 0));
    uint mw, mh;
    mirrorDepth.GetDimensions(mw, mh);
    float2 uv = (float2(px) + 0.5) / float2(mw, mh);
    float4 clip = float4(uv.x * 2 - 1, 1 - uv.y * 2, d, 1);
    float4x4 invVP = mat_inverse(mirrorVP);
    float4 wp4 = mul(clip, invVP);
    if (abs(wp4.w) < 1e-6) return float4(0,0,0,0);
    float3 wp = wp4.xyz / wp4.w;
    float4 sp4 = mul(float4(wp, 1), sunMat);
    float3 sc = sp4.xyz / sp4.w;
    if (sc.x < 0 || sc.x > 1 || sc.y < 0 || sc.y > 1 || sc.z < 0 || sc.z > 1)
        return float4(0,0,0,0);
    float sm = sunShadow.Sample(smpPoint, sc.xy);
    float shad = (sc.z > sm + 0.0005) ? 0.45f : 0.0f;
    return float4(0, 0, 0, shad);
})";

        constexpr const char* k_ps_ms_src = R"(
Texture2DMS<float> mirrorDepth : register(t0);
Texture2D<float> sunShadow   : register(t1);
SamplerState smpPoint : register(s0);
cbuffer Mats : register(b0)
{
    float4x4 mirrorVP;
    float4x4 sunMat;
};
float4x4 mat_inverse(float4x4 m)
{
    float n11=m[0][0],n12=m[1][0],n13=m[2][0],n14=m[3][0];
    float n21=m[0][1],n22=m[1][1],n23=m[2][1],n24=m[3][1];
    float n31=m[0][2],n32=m[1][2],n33=m[2][2],n34=m[3][2];
    float n41=m[0][3],n42=m[1][3],n43=m[2][3],n44=m[3][3];
    float t11=n23*n34*n42-n24*n33*n42+n24*n32*n43-n22*n34*n43-n23*n32*n44+n22*n33*n44;
    float t12=n14*n33*n42-n13*n34*n42-n14*n32*n43+n12*n34*n43+n13*n32*n44-n12*n33*n44;
    float t13=n13*n24*n42-n14*n23*n42+n14*n22*n43-n12*n24*n43-n13*n22*n44+n12*n23*n44;
    float t14=n14*n23*n32-n13*n24*n32-n14*n22*n33+n12*n24*n33+n13*n22*n34-n12*n23*n34;
    float det=n11*t11+n21*t12+n31*t13+n41*t14;
    float idet=1.0f/det;
    float4x4 ret;
    ret[0][0]=t11*idet;
    ret[0][1]=(n24*n33*n41-n23*n34*n41-n24*n31*n43+n21*n34*n43+n23*n31*n44-n21*n33*n44)*idet;
    ret[0][2]=(n22*n34*n41-n24*n32*n41+n24*n31*n42-n21*n34*n42-n22*n31*n44+n21*n32*n44)*idet;
    ret[0][3]=(n23*n32*n41-n22*n33*n41-n23*n31*n42+n21*n33*n42+n22*n31*n43-n21*n32*n43)*idet;
    ret[1][0]=t12*idet;
    ret[1][1]=(n13*n34*n41-n14*n33*n41+n14*n31*n43-n11*n34*n43-n13*n31*n44+n11*n33*n44)*idet;
    ret[1][2]=(n14*n32*n41-n12*n34*n41-n14*n31*n42+n11*n34*n42+n12*n31*n44-n11*n32*n44)*idet;
    ret[1][3]=(n12*n33*n41-n13*n32*n41+n13*n31*n42-n11*n33*n42-n12*n31*n43+n11*n32*n43)*idet;
    ret[2][0]=t13*idet;
    ret[2][1]=(n14*n23*n41-n13*n24*n41-n14*n21*n43+n11*n24*n43+n13*n21*n44-n11*n23*n44)*idet;
    ret[2][2]=(n12*n24*n41-n14*n22*n41+n14*n21*n42-n11*n24*n42-n12*n21*n44+n11*n22*n44)*idet;
    ret[2][3]=(n13*n22*n41-n12*n23*n41-n13*n21*n42+n11*n23*n42+n12*n21*n43-n11*n22*n43)*idet;
    ret[3][0]=t14*idet;
    ret[3][1]=(n13*n24*n31-n14*n23*n31+n14*n21*n33-n11*n24*n33-n13*n21*n34+n11*n23*n34)*idet;
    ret[3][2]=(n14*n22*n31-n12*n24*n31-n14*n21*n32+n11*n24*n32+n12*n21*n34-n11*n22*n34)*idet;
    ret[3][3]=(n12*n23*n31-n13*n22*n31+n13*n21*n32-n11*n23*n32-n12*n21*n33+n11*n22*n33)*idet;
    return ret;
}
float4 main(float4 pos : SV_POSITION) : SV_TARGET
{
    uint2 px = uint2(pos.xy);
    float d = mirrorDepth.Load(int2(px), 0);
    uint mw, mh, ns;
    mirrorDepth.GetDimensions(mw, mh, ns);
    float2 uv = (float2(px) + 0.5) / float2(mw, mh);
    float4 clip = float4(uv.x * 2 - 1, 1 - uv.y * 2, d, 1);
    float4x4 invVP = mat_inverse(mirrorVP);
    float4 wp4 = mul(clip, invVP);
    if (abs(wp4.w) < 1e-6) return float4(0,0,0,0);
    float3 wp = wp4.xyz / wp4.w;
    float4 sp4 = mul(float4(wp, 1), sunMat);
    float3 sc = sp4.xyz / sp4.w;
    if (sc.x < 0 || sc.x > 1 || sc.y < 0 || sc.y > 1 || sc.z < 0 || sc.z > 1)
        return float4(0,0,0,0);
    float sm = sunShadow.Sample(smpPoint, sc.xy);
    float shad = (sc.z > sm + 0.0005) ? 0.45f : 0.0f;
    return float4(0, 0, 0, shad);
})";

        ID3D11VertexShader* ms_vs = nullptr;
        ID3D11PixelShader* ms_ps_shadow = nullptr;
        ID3D11PixelShader* ms_ps_ms = nullptr;
        ID3D11DeviceContext* ms_defctx = nullptr;
        ID3D11Buffer* ms_cb_mats = nullptr;
        ID3D11SamplerState* ms_smp = nullptr;
        ID3D11BlendState* ms_blend = nullptr;
        ID3D11DepthStencilState* ms_ds_off = nullptr;
        ID3D11RasterizerState* ms_rs = nullptr;

        ID3D11RenderTargetView* ms_mirror_rtv = nullptr;
        ID3D11DepthStencilView* ms_mirror_dsv = nullptr;
        ID3D11ShaderResourceView* ms_mirror_depth = nullptr;
        bool ms_mirror_depth_ms = false;
        uint32_t ms_mirror_w = 0, ms_mirror_h = 0;
        std::unordered_map< ID3D11RenderTargetView*, ID3D11Resource* > ms_rtv_depth;
        std::unordered_map< ID3D11Resource*, ID3D11ShaderResourceView* > ms_tex_srv;
        std::unordered_map< ID3D11Resource*, bool > ms_tex_ms;
        ID3D11ShaderResourceView* ms_sun_srv = nullptr;

        // offsets em floats dentro do cb[0] do jogo - capturados vivos das escritas
        // UpdateSubresource (o buffer e um anel, offset fixo nao serve)
        ID3D11Resource* ms_cb0 = nullptr;
        UINT ms_view_off = 0;
        UINT ms_sun_off = 0;
        UINT ms_mirror_vp_off = 0;
        bool ms_vp_done = false;
        int ms_skip_log = 0;
        int ms_skip_log2 = 0;
        int ms_pass_log = 0;

        uint64_t hash_bytes( const void* p, SIZE_T n )
        {
            const auto* b = static_cast< const uint8_t* >( p );
            uint64_t h = 14695981039346656037ull;
            for ( SIZE_T i = 0; i < n; ++i ) { h ^= b[ i ]; h *= 1099511628211ull; }
            return h;
        }

        uint64_t vfunc_addr( void* obj, const int slot )
        {
            return ( *reinterpret_cast< uint64_t** >( obj ) )[ slot ];
        }

        // classifica o alvo de render uma vez so: maior area = tela principal;
        // alvo colorido menor = candidato a espelho (tamanho novo loga uma vez)
        int classify_rtv( ID3D11RenderTargetView* rtv )
        {
            if ( rtv == nullptr ) return view_depth_only;
            if ( const auto it = ms_rtv_kind.find( rtv ); it != ms_rtv_kind.end() )
            {
                if ( const auto d = ms_rtv_dims.find( rtv ); d != ms_rtv_dims.end() )
                {
                    ms_last_rtv_w = static_cast< uint32_t >( d->second >> 32 );
                    ms_last_rtv_h = static_cast< uint32_t >( d->second );
                }
                return it->second;
            }
            int kind = view_aux;
            ID3D11Resource* res = nullptr;
            rtv->GetResource( &res );
            ID3D11Texture2D* tex = nullptr;
            if ( res != nullptr &&
                 SUCCEEDED( res->QueryInterface( __uuidof( ID3D11Texture2D ),
                                                 reinterpret_cast< void** >( &tex ) ) ) &&
                 tex != nullptr )
            {
                D3D11_TEXTURE2D_DESC d{};
                tex->GetDesc( &d );
                const uint32_t area = d.Width * d.Height;
                ms_last_rtv_w = d.Width;
                ms_last_rtv_h = d.Height;
                ms_rtv_dims.emplace( rtv,
                    ( static_cast< uint64_t >( d.Width ) << 32 ) | d.Height );
                if ( area >= ms_main_area )
                {
                    ms_main_area = area;
                    kind = view_main;
                }
                else if ( ms_rtv_sizes_seen.insert(
                              ( static_cast< uint64_t >( d.Width ) << 32 ) | d.Height ).second )
                {
                    CCore::g_instance->info(
                        "mirror_shadows: alvo menor {}x{} (rtv={:p})", d.Width, d.Height,
                        static_cast< void* >( rtv ) );
                }
                tex->Release();
            }
            if ( res != nullptr ) res->Release();
            ms_rtv_kind.emplace( rtv, kind );
            return kind;
        }

        // so vira espelho o alvo pequeno que chega atrelado a um depth de
        // tamanho igual (passe de profundidade do espelho os usa juntos)
        bool try_promote_mirror( ID3D11RenderTargetView* rtv,
                                 ID3D11DepthStencilView* dsv )
        {
            if ( dsv == nullptr || ms_last_rtv_w == 0 ||
                 ms_last_rtv_w > 2048 || ms_last_rtv_h > 2048 ||
                 static_cast< uint64_t >( ms_last_rtv_w ) * ms_last_rtv_h >
                     2048ull * 1024ull )
                return false;
            ID3D11Resource* dres = nullptr;
            dsv->GetResource( &dres );
            ID3D11Texture2D* tex = nullptr;
            bool match = false;
            if ( dres != nullptr &&
                 SUCCEEDED( dres->QueryInterface( __uuidof( ID3D11Texture2D ),
                                                  reinterpret_cast< void** >( &tex ) ) ) &&
                 tex != nullptr )
            {
                D3D11_TEXTURE2D_DESC d{};
                tex->GetDesc( &d );
                match = d.Width == ms_last_rtv_w && d.Height == ms_last_rtv_h &&
                        ( d.BindFlags & D3D11_BIND_DEPTH_STENCIL ) != 0;
                tex->Release();
            }
            if ( dres == nullptr ) return false;
            if ( !match ) { dres->Release(); return false; }
            ms_rtv_kind[ rtv ] = view_mirror;
            auto& slot = ms_rtv_depth[ rtv ];
            if ( slot != dres )
            {
                if ( slot != nullptr ) slot->Release();
                slot = dres;
            }
            else dres->Release();
            return true;
        }

        void note_mirror_dsv( ID3D11DepthStencilView* dsv )
        {
            if ( dsv == nullptr ) return;
            __try
            {
                ID3D11Resource* res = nullptr;
                dsv->GetResource( &res );
                ID3D11Texture2D* tex = nullptr;
                if ( res != nullptr &&
                     SUCCEEDED( res->QueryInterface( __uuidof( ID3D11Texture2D ),
                                                     reinterpret_cast< void** >( &tex ) ) ) &&
                     tex != nullptr )
                {
                    D3D11_TEXTURE2D_DESC d{};
                    tex->GetDesc( &d );
                    if ( ms_dsv_sizes_seen.insert(
                             ( static_cast< uint64_t >( d.Width ) << 32 ) | d.Height ).second )
                    {
                        CCore::g_instance->info(
                            "mirror_shadows: depth de espelho {}x{} fmt={} bind=0x{:X} samples={}",
                            d.Width, d.Height, static_cast< int >( d.Format ), d.BindFlags,
                            d.SampleDesc.Count );
                    }
                    tex->Release();
                }
                if ( res != nullptr ) res->Release();
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }

        // copia o cbuffer pra um staging e despeja os floats - so assim o
        // conteudo (matriz sol->sombra) sai da GPU pra eu identificar no log
        void dump_ps_cbuffers( ID3D11DeviceContext* ctx, const char* tag )
        {
            ID3D11Buffer* bufs[ 14 ] = {};
            ctx->PSGetConstantBuffers( 0, 14, bufs );
            bool any = false;
            for ( int i = 0; i < 14; ++i )
            {
                ID3D11Buffer* buf = bufs[ i ];
                if ( buf == nullptr ) continue;
                any = true;
                D3D11_BUFFER_DESC bd{};
                buf->GetDesc( &bd );
                if ( ms_staging == nullptr || ms_staging_size < bd.ByteWidth )
                {
                    if ( ms_staging != nullptr ) ms_staging->Release();
                    D3D11_BUFFER_DESC sd{};
                    sd.ByteWidth = bd.ByteWidth;
                    sd.Usage = D3D11_USAGE_STAGING;
                    sd.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                    if ( FAILED( ms_device->CreateBuffer( &sd, nullptr, &ms_staging ) ) )
                    {
                        ms_staging = nullptr;
                        buf->Release();
                        continue;
                    }
                    ms_staging_size = bd.ByteWidth;
                }
                ctx->CopyResource( ms_staging, buf );
                D3D11_MAPPED_SUBRESOURCE m{};
                if ( FAILED( ctx->Map( ms_staging, 0, D3D11_MAP_READ, 0, &m ) ) )
                {
                    buf->Release();
                    continue;
                }
                const auto* f = static_cast< const float* >( m.pData );
                const UINT n = min( bd.ByteWidth / 4, 64u );
                std::string s;
                for ( UINT k = 0; k < n; ++k )
                {
                    char tmp[ 40 ];
                    sprintf_s( tmp, "%s%.4g", k == 0 ? "" : " ", static_cast< double >( f[ k ] ) );
                    s += tmp;
                }
                ctx->Unmap( ms_staging, 0 );
                CCore::g_instance->info(
                    "mirror_shadows: {} cb[{}] {} bytes = {}", tag, i, bd.ByteWidth, s );
                buf->Release();
            }
            if ( !any )
                CCore::g_instance->info(
                    "mirror_shadows: {} nenhum cbuffer atrelado no ps", tag );
        }

        // SRV R24 pra ler o depth typeless do espelho como textura normal no ps
        ID3D11ShaderResourceView* srv_for_depth( ID3D11Resource* res )
        {
            if ( res == nullptr ) return nullptr;
            if ( const auto it = ms_tex_srv.find( res ); it != ms_tex_srv.end() )
                return it->second;
            ID3D11ShaderResourceView* srv = nullptr;
            ID3D11Texture2D* tex = nullptr;
            D3D11_SHADER_RESOURCE_VIEW_DESC sd{};
            sd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            sd.Texture2D.MipLevels = 1;
            if ( SUCCEEDED( res->QueryInterface( __uuidof( ID3D11Texture2D ),
                                                 reinterpret_cast< void** >( &tex ) ) ) &&
                 tex != nullptr )
            {
                D3D11_TEXTURE2D_DESC td{};
                tex->GetDesc( &td );
                switch ( td.Format )
                {
                case DXGI_FORMAT_R32G8X24_TYPELESS:
                    sd.Format = DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS; break;
                case DXGI_FORMAT_R32_TYPELESS:
                    sd.Format = DXGI_FORMAT_R32_FLOAT; break;
                case DXGI_FORMAT_R16_TYPELESS:
                    sd.Format = DXGI_FORMAT_R16_UNORM; break;
                case DXGI_FORMAT_R24G8_TYPELESS:
                    sd.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS; break;
                default: sd.Format = td.Format; break;
                }
                if ( td.SampleDesc.Count > 1 )
                {
                    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
                    sd.Texture2DMS.UnusedField_NothingToDefine = 0;
                    ms_tex_ms[ res ] = true;
                }
                else ms_tex_ms[ res ] = false;
                tex->Release();
            }
            const HRESULT hr = ms_device->CreateShaderResourceView( res, &sd, &srv );
            if ( FAILED( hr ) )
            {
                srv = nullptr;
                if ( ms_skip_log2++ < 30 )
                    CCore::g_instance->info(
                        "mirror_shadows: srv de depth falhou hr=0x{:X}",
                        static_cast< unsigned >( hr ) );
            }
            ms_tex_srv.emplace( res, srv );
            return srv;
        }

        bool create_pass()
        {
            if ( ms_vs != nullptr ) return true;
            ID3DBlob* b = nullptr;
            if ( FAILED( D3DCompile( k_vs_src, strlen( k_vs_src ), nullptr, nullptr,
                                     nullptr, "main", "vs_5_0", 0, 0, &b, nullptr ) ) )
                return false;
            HRESULT hr = ms_device->CreateVertexShader(
                b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ms_vs );
            b->Release();
            if ( FAILED( hr ) ) return false;
            if ( FAILED( D3DCompile( k_ps_src, strlen( k_ps_src ), nullptr, nullptr,
                                     nullptr, "main", "ps_5_0", 0, 0, &b, nullptr ) ) )
                return false;
            hr = ms_device->CreatePixelShader(
                b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ms_ps_shadow );
            b->Release();
            if ( FAILED( hr ) ) return false;
            if ( FAILED( D3DCompile( k_ps_ms_src, strlen( k_ps_ms_src ), nullptr,
                                     nullptr, nullptr, "main", "ps_5_0", 0, 0,
                                     &b, nullptr ) ) ) return false;
            hr = ms_device->CreatePixelShader(
                b->GetBufferPointer(), b->GetBufferSize(), nullptr, &ms_ps_ms );
            b->Release();
            if ( FAILED( hr ) ) return false;
            if ( FAILED( ms_device->CreateDeferredContext( 0, &ms_defctx ) ) ||
                 ms_defctx == nullptr ) return false;
            D3D11_BUFFER_DESC cbd{};
            cbd.ByteWidth = 128;
            cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            if ( FAILED( ms_device->CreateBuffer( &cbd, nullptr, &ms_cb_mats ) ) )
                return false;
            D3D11_SAMPLER_DESC sd{};
            sd.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
            sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sd.MaxLOD = D3D11_FLOAT32_MAX;
            if ( FAILED( ms_device->CreateSamplerState( &sd, &ms_smp ) ) ) return false;
            D3D11_BLEND_DESC bl{};
            bl.RenderTarget[ 0 ].BlendEnable = TRUE;
            bl.RenderTarget[ 0 ].SrcBlend = D3D11_BLEND_ZERO;
            bl.RenderTarget[ 0 ].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            bl.RenderTarget[ 0 ].BlendOp = D3D11_BLEND_OP_ADD;
            bl.RenderTarget[ 0 ].SrcBlendAlpha = D3D11_BLEND_ZERO;
            bl.RenderTarget[ 0 ].DestBlendAlpha = D3D11_BLEND_ONE;
            bl.RenderTarget[ 0 ].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            bl.RenderTarget[ 0 ].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
            if ( FAILED( ms_device->CreateBlendState( &bl, &ms_blend ) ) ) return false;
            D3D11_DEPTH_STENCIL_DESC dd{};
            if ( FAILED( ms_device->CreateDepthStencilState( &dd, &ms_ds_off ) ) )
                return false;
            D3D11_RASTERIZER_DESC rd{};
            rd.FillMode = D3D11_FILL_SOLID;
            rd.CullMode = D3D11_CULL_NONE;
            rd.DepthClipEnable = TRUE;
            if ( FAILED( ms_device->CreateRasterizerState( &rd, &ms_rs ) ) ) return false;
            return true;
        }

        // roda o passe sobre o rtv do espelho guardado: copia as matrizes do cb do
        // jogo pro nosso (copia GPU->GPU) e desenha o triangulo com blend escurecedor
        bool ms_in_pass = false;

        void run_shadow_pass( ID3D11DeviceContext* ctx )
        {
            if ( ms_in_pass ) return;
            if ( ms_mirror_rtv == nullptr || ms_sun_srv == nullptr ||
                 ms_ps_shadow == nullptr || ms_ps_ms == nullptr )
            {
                if ( ms_sun_srv != nullptr && ms_skip_log++ < 30 )
                    CCore::g_instance->info(
                        "mirror_shadows: passe pulado (rtv={} sun={} ps={})",
                        static_cast< void* >( ms_mirror_rtv ),
                        static_cast< void* >( ms_sun_srv ),
                        static_cast< void* >( ms_ps_shadow ) );
                return;
            }
            ms_in_pass = true;
            ID3D11ShaderResourceView* depth_srv = ms_mirror_depth;
            ID3D11PixelShader* ps = ms_mirror_depth_ms ? ms_ps_ms : ms_ps_shadow;
            if ( depth_srv == nullptr && ms_mirror_dsv != nullptr )
            {
                ID3D11Resource* res = nullptr;
                ms_mirror_dsv->GetResource( &res );
                depth_srv = srv_for_depth( res );
                if ( res != nullptr )
                {
                    const auto it = ms_tex_ms.find( res );
                    if ( it != ms_tex_ms.end() && it->second ) ps = ms_ps_ms;
                    res->Release();
                }
            }
            if ( depth_srv == nullptr )
            {
                const auto it = ms_rtv_depth.find( ms_mirror_rtv );
                if ( it != ms_rtv_depth.end() && it->second != nullptr )
                {
                    depth_srv = srv_for_depth( it->second );
                    const auto m = ms_tex_ms.find( it->second );
                    if ( m != ms_tex_ms.end() && m->second ) ps = ms_ps_ms;
                }
            }
            if ( depth_srv == nullptr )
            {
                ms_in_pass = false;
                if ( ms_skip_log2++ < 30 )
                    CCore::g_instance->info(
                        "mirror_shadows: passe pulado (depth srv nulo, dsv={})",
                        static_cast< void* >( ms_mirror_dsv ) );
                return;
            }
            ID3D11Resource* mres = nullptr;
            ms_mirror_rtv->GetResource( &mres );
            D3D11_VIEWPORT vp{};
            if ( mres != nullptr )
            {
                ID3D11Texture2D* tex = nullptr;
                if ( SUCCEEDED( mres->QueryInterface( __uuidof( ID3D11Texture2D ),
                                                      reinterpret_cast< void** >( &tex ) ) ) &&
                     tex != nullptr )
                {
                    D3D11_TEXTURE2D_DESC d{};
                    tex->GetDesc( &d );
                    vp.Width = static_cast< float >( d.Width );
                    vp.Height = static_cast< float >( d.Height );
                    vp.MaxDepth = 1.f;
                    tex->Release();
                }
                mres->Release();
            }
            if ( vp.Width == 0 || vp.Height == 0 )
            {
                ms_in_pass = false;
                return;
            }
            if ( ms_defctx == nullptr )
            {
                ms_in_pass = false;
                return;
            }
            ID3D11DeviceContext* dc = ms_defctx;
            dc->IASetInputLayout( nullptr );
            dc->IASetPrimitiveTopology( D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST );
            dc->VSSetShader( ms_vs, nullptr, 0 );
            dc->PSSetShader( ps, nullptr, 0 );
            ID3D11ShaderResourceView* srvs[ 2 ] = { depth_srv, ms_sun_srv };
            dc->PSSetShaderResources( 0, 2, srvs );
            dc->PSSetSamplers( 0, 1, &ms_smp );
            dc->PSSetConstantBuffers( 0, 1, &ms_cb_mats );
            dc->OMSetRenderTargets( 1, &ms_mirror_rtv, nullptr );
            dc->OMSetBlendState( ms_blend, nullptr, 0xffffffff );
            dc->OMSetDepthStencilState( ms_ds_off, 0 );
            dc->RSSetState( ms_rs );
            dc->RSSetViewports( 1, &vp );
            dc->Draw( 3, 0 );
            ID3D11CommandList* cl = nullptr;
            if ( SUCCEEDED( dc->FinishCommandList( FALSE, &cl ) ) && cl != nullptr )
            {
                ctx->ExecuteCommandList( cl, TRUE );
                cl->Release();
                if ( ms_pass_log++ < 20 )
                    CCore::g_instance->info(
                        "mirror_shadows: passe executado (vp_off={} sun_off={})",
                        ms_mirror_vp_off, ms_sun_off );
            }
            ms_in_pass = false;
        }

        // shadow map = textura criada com BIND_DEPTH_STENCIL sendo lida como
        // resource: o jogo so amostra depth assim nos passes de luz
        void note_mirror_depth_srv( ID3D11ShaderResourceView* srv, const bool is_depth,
                                    const bool is_ms, const uint32_t w, const uint32_t h )
        {
            if ( !is_depth || ms_cur_view != view_mirror ||
                 w != ms_mirror_w || h != ms_mirror_h || w == 0 ||
                 ms_mirror_depth == srv ) return;
            if ( ms_mirror_depth != nullptr ) ms_mirror_depth->Release();
            srv->AddRef();
            ms_mirror_depth = srv;
            ms_mirror_depth_ms = is_ms;
        }

        bool srv_is_depth_map( ID3D11ShaderResourceView* srv )
        {
            if ( srv == nullptr ) return false;
            if ( const auto it = ms_srv_is_depth.find( srv ); it != ms_srv_is_depth.end() )
            {
                if ( it->second )
                {
                    const auto d = ms_srv_dims.find( srv );
                    if ( d != ms_srv_dims.end() )
                        note_mirror_depth_srv( srv, true, ( d->second >> 63 ) != 0,
                            static_cast< uint32_t >( ( d->second >> 32 ) & 0x7fffffff ),
                            static_cast< uint32_t >( d->second ) );
                }
                return it->second;
            }
            bool is_depth = false, is_ms = false;
            uint32_t w = 0, h = 0;
            [&]() {
                __try
                {
                    ID3D11Resource* res = nullptr;
                    srv->GetResource( &res );
                    ID3D11Texture2D* tex = nullptr;
                    if ( res != nullptr &&
                         SUCCEEDED( res->QueryInterface( __uuidof( ID3D11Texture2D ),
                                                         reinterpret_cast< void** >( &tex ) ) ) &&
                         tex != nullptr )
                    {
                        D3D11_TEXTURE2D_DESC d{};
                        tex->GetDesc( &d );
                        w = d.Width; h = d.Height;
                        is_depth = ( d.BindFlags & D3D11_BIND_DEPTH_STENCIL ) != 0;
                        is_ms = d.SampleDesc.Count > 1;
                        tex->Release();
                    }
                    if ( res != nullptr ) res->Release();
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }();
            ms_srv_is_depth.emplace( srv, is_depth );
            ms_srv_dims.emplace( srv,
                ( static_cast< uint64_t >( w ) << 32 ) | h |
                ( is_ms ? ( 1ull << 63 ) : 0 ) );
            note_mirror_depth_srv( srv, is_depth, is_ms, w, h );
            if ( is_depth && ms_cur_view == view_main )
            {
                if ( w == 4096 && ms_sun_srv != srv )
                {
                    if ( ms_sun_srv != nullptr ) ms_sun_srv->Release();
                    srv->AddRef();
                    ms_sun_srv = srv;
                }
                if ( ms_depth_srv_views[ ( static_cast< uint64_t >( w ) << 32 ) | h ]++ < 3 )
                {
                    CCore::g_instance->info(
                        "mirror_shadows: shadow map {}x{} amostrado na view principal (srv={:p})",
                        w, h, static_cast< void* >( srv ) );
                }
            }
            return is_depth;
        }

        void __stdcall hk_ps_set_srv( ID3D11DeviceContext* ctx, UINT start, UINT count,
                                      ID3D11ShaderResourceView* const* srvs )
        {
            if ( ctx == ms_context && enabled() && srvs != nullptr )
            {
                bool saw_depth = false;
                __try
                {
                    for ( UINT i = 0; i < count && i < 16; ++i )
                        saw_depth = srv_is_depth_map( srvs[ i ] ) || saw_depth;
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                const DWORD now = GetTickCount();
                if ( saw_depth && ms_cur_view == view_main )
                {
                    __try
                    {
                        ID3D11Buffer* gcb = nullptr;
                        ctx->PSGetConstantBuffers( 0, 1, &gcb );
                        if ( gcb != nullptr && ms_cb_mats != nullptr )
                        {
                            D3D11_BOX b{};
                            b.left = 80; b.right = 144; b.bottom = b.back = 1;
                            ctx->CopySubresourceRegion( ms_cb_mats, 0, 64, 0, 0,
                                                        gcb, 0, &b );
                        }
                        if ( gcb != nullptr ) gcb->Release();
                    }
                    __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                    if ( now - ms_last_sun_dump >= 5000 )
                    {
                        ms_last_sun_dump = now;
                        __try { dump_ps_cbuffers( ctx, "sol" ); }
                        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                    }
                }
            }
            orig_ps_srv( ctx, start, count, srvs );
        }

        void record_ps_cbs( ID3D11DeviceContext* ctx, UINT start, UINT count,
                            ID3D11Buffer* const* bufs )
        {
            if ( ctx != ms_context || !enabled() || bufs == nullptr || start >= 8 ) return;
            for ( UINT i = 0; i < count && start + i < 8; ++i ) ms_ps_cb[ start + i ] = bufs[ i ];
        }

        void __stdcall hk_ps_set_cb( ID3D11DeviceContext* ctx, UINT start, UINT count,
                                     ID3D11Buffer* const* bufs )
        {
            if ( ctx == ms_context ) ++ms_cb_binds;
            record_ps_cbs( ctx, start, count, bufs );
            orig_ps_cb( ctx, start, count, bufs );
        }

        void __stdcall hk_ps_set_cb1( ID3D11DeviceContext* ctx, UINT start, UINT count,
                                      ID3D11Buffer* const* bufs, const UINT* first,
                                      const UINT* num )
        {
            if ( ctx == ms_context ) ++ms_cb1_binds;
            record_ps_cbs( ctx, start, count, bufs );
            orig_ps_cb1( ctx, start, count, bufs, first, num );
        }

        HRESULT __stdcall hk_create_pixel_shader( ID3D11Device* dev, const void* bytecode,
                                                  SIZE_T len, ID3D11ClassLinkage* linkage,
                                                  ID3D11PixelShader** out )
        {
            const HRESULT hr = orig_create_ps( dev, bytecode, len, linkage, out );
            if ( SUCCEEDED( hr ) && out != nullptr && *out != nullptr &&
                 bytecode != nullptr && len > 0 && enabled() )
            {
                std::lock_guard lk( ms_mtx );
                ms_shader_hash.emplace( *out, hash_bytes( bytecode, len ) );
                ++ms_ps_made;
            }
            return hr;
        }

        // classifica janelas de 16 floats escritas no cb[0]: coeficientes ~1e-4
        // com linha (0,0,0,1) = projecao ortografica (matriz de sombra);
        // linha 4 sem ser unitaria = viewproj (perspectiva) da vista
        void note_cb_write( ID3D11Resource* res, const D3D11_BOX* box, const void* data )
        {
            if ( res == nullptr || box == nullptr || data == nullptr ) return;
            if ( ms_cb0 == nullptr )
            {
                ID3D11Buffer* b = nullptr;
                if ( FAILED( res->QueryInterface( __uuidof( ID3D11Buffer ),
                                                  reinterpret_cast< void** >( &b ) ) ) ||
                     b == nullptr ) return;
                D3D11_BUFFER_DESC d{};
                b->GetDesc( &d );
                b->Release();
                if ( d.ByteWidth == 2097152 ) ms_cb0 = res;
                else return;
            }
            if ( res != ms_cb0 ) return;
            const auto* f = static_cast< const float* >( data );
            const UINT base = box->left / 4;
            const UINT total = min( ( box->right - box->left ) / 4, 4096u );
            for ( UINT i = 0; i + 16 <= total; i += 16 )
            {
                const float* m = f + i;
                const bool unit_last = m[ 12 ] == 0.f && m[ 13 ] == 0.f &&
                                       m[ 14 ] == 0.f && m[ 15 ] == 1.f;
                float vmax = 0.f, vmin = 1e9f;
                for ( int k = 0; k < 12; ++k )
                {
                    const float a = fabsf( m[ k ] );
                    if ( a > 1e-7f ) { vmax = a > vmax ? a : vmax; vmin = a < vmin ? a : vmin; }
                }
                if ( unit_last && vmax > 1e-6f && vmax < 0.01f )
                {
                    if ( ms_sun_off != base + i )
                        CCore::g_instance->info(
                            "mirror_shadows: matriz de sombra em off={}", base + i );
                    ms_sun_off = base + i;
                }
                else if ( !unit_last && vmax > 0.01f && vmax < 1e4f )
                {
                    ms_view_off = base + i;
                }
            }
        }

        void __stdcall hk_update_sub( ID3D11DeviceContext* ctx, ID3D11Resource* res,
                                      UINT sub, const D3D11_BOX* box, const void* data,
                                      UINT pitch, UINT depth_pitch )
        {
            if ( ctx == ms_context && enabled() )
            {
                __try { note_cb_write( res, box, data ); }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }
            orig_update_sub( ctx, res, sub, box, data, pitch, depth_pitch );
        }

        void __stdcall hk_update_sub1( ID3D11DeviceContext* ctx, ID3D11Resource* res,
                                       UINT sub, const D3D11_BOX* box, const void* data,
                                       UINT pitch, UINT depth_pitch, UINT flags )
        {
            if ( ctx == ms_context && enabled() )
            {
                __try { note_cb_write( res, box, data ); }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }
            orig_update_sub1( ctx, res, sub, box, data, pitch, depth_pitch, flags );
        }

        void __stdcall hk_ps_set_shader( ID3D11DeviceContext* ctx, ID3D11PixelShader* ps,
                                         ID3D11ClassInstance* const* inst, UINT count )
        {
            if ( ctx == ms_context && enabled() ) ms_bound_ps = ps;
            orig_ps_set( ctx, ps, inst, count );
        }

        void track_rt( ID3D11DeviceContext* ctx, const UINT count,
                       ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv )
        {
            if ( ctx != ms_context || ms_in_pass ) return;
            __try
            {
                const int old = ms_cur_view;
                ms_cur_view = ( count == 0 || rtvs == nullptr || rtvs[ 0 ] == nullptr )
                    ? view_depth_only
                    : classify_rtv( rtvs[ 0 ] );
                if ( ms_cur_view == view_aux && rtvs != nullptr && rtvs[ 0 ] != nullptr &&
                     try_promote_mirror( rtvs[ 0 ], dsv ) )
                    ms_cur_view = view_mirror;
                if ( ms_cur_view == view_mirror )
                {
                    if ( ms_mirror_rtv != nullptr && ms_mirror_rtv != rtvs[ 0 ] )
                        run_shadow_pass( ctx );
                    ms_mirror_rtv = rtvs[ 0 ];
                    ms_mirror_w = ms_last_rtv_w;
                    ms_mirror_h = ms_last_rtv_h;
                    if ( ms_mirror_depth != nullptr ) { ms_mirror_depth->Release(); ms_mirror_depth = nullptr; }
                    if ( ms_mirror_dsv != nullptr ) { ms_mirror_dsv->Release(); ms_mirror_dsv = nullptr; }
                    if ( dsv != nullptr )
                    {
                        dsv->AddRef();
                        ms_mirror_dsv = dsv;
                        ID3D11Resource* dres = nullptr;
                        dsv->GetResource( &dres );
                        if ( dres != nullptr )
                        {
                            auto& slot = ms_rtv_depth[ ms_mirror_rtv ];
                            if ( slot != dres )
                            {
                                if ( slot != nullptr ) slot->Release();
                                slot = dres;
                            }
                            else dres->Release();
                        }
                    }
                    ms_mirror_vp_off = ms_view_off;
                    ms_vp_done = false;
                    note_mirror_dsv( ms_mirror_dsv );
                }
                else if ( old == view_mirror && ms_mirror_rtv != nullptr )
                {
                    run_shadow_pass( ctx );
                    ms_mirror_rtv = nullptr;
                    if ( ms_mirror_dsv != nullptr ) { ms_mirror_dsv->Release(); ms_mirror_dsv = nullptr; }
                    if ( ms_mirror_depth != nullptr ) { ms_mirror_depth->Release(); ms_mirror_depth = nullptr; }
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) { ms_cur_view = view_unknown; ms_in_pass = false; }
        }

        void __stdcall hk_om_set_rt( ID3D11DeviceContext* ctx, UINT count,
                                     ID3D11RenderTargetView* const* rtvs,
                                     ID3D11DepthStencilView* dsv )
        {
            if ( enabled() ) track_rt( ctx, count, rtvs, dsv );
            orig_om_rt( ctx, count, rtvs, dsv );
        }

        void __stdcall hk_om_set_rt_uav( ID3D11DeviceContext* ctx, UINT count,
                                         ID3D11RenderTargetView* const* rtvs,
                                         ID3D11DepthStencilView* dsv,
                                         UINT uav_slot, UINT uav_count,
                                         ID3D11UnorderedAccessView* const* uavs,
                                         const UINT* counts )
        {
            if ( enabled() ) track_rt( ctx, count, rtvs, dsv );
            orig_om_rt_uav( ctx, count, rtvs, dsv, uav_slot, uav_count, uavs,
                            counts );
        }

        DWORD ms_last_mirror_dump = 0;

        void on_game_draw( ID3D11DeviceContext* ctx )
        {
            ++ms_draws;
            if ( ms_cur_view != view_mirror ) return;
            ++ms_mirror_draws;
            if ( !ms_vp_done )
            {
                ms_vp_done = true;
                __try
                {
                    ID3D11Buffer* gcb = nullptr;
                    ctx->PSGetConstantBuffers( 0, 1, &gcb );
                    if ( gcb != nullptr && ms_cb_mats != nullptr )
                    {
                        D3D11_BOX b{};
                        b.left = 64; b.right = 128; b.bottom = b.back = 1;
                        ctx->CopySubresourceRegion( ms_cb_mats, 0, 0, 0, 0, gcb, 0, &b );
                    }
                    if ( gcb != nullptr ) gcb->Release();
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }
            const DWORD now = GetTickCount();
            if ( now - ms_last_mirror_dump >= 5000 )
            {
                ms_last_mirror_dump = now;
                __try { dump_ps_cbuffers( ctx, "espelho" ); }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }
        }

        void __stdcall hk_draw_indexed( ID3D11DeviceContext* ctx, UINT index_count,
                                        UINT start_index, INT base_vertex )
        {
            if ( ctx == ms_context && enabled() ) on_game_draw( ctx );
            orig_draw_i( ctx, index_count, start_index, base_vertex );
        }

        void __stdcall hk_draw( ID3D11DeviceContext* ctx, UINT vertex_count, UINT start_vertex )
        {
            if ( ctx == ms_context && enabled() ) on_game_draw( ctx );
            orig_draw( ctx, vertex_count, start_vertex );
        }

        bool install_hooks()
        {
            auto* mgr = CCore::g_instance->get_hooks_manager();
            // create() monta o trampoline sem ativar: o ponteiro do original ja
            // existe antes do hook poder ser executado por outra thread
            auto reg = [&]( const char* name, void* obj, int slot, uint64_t fn,
                            std::shared_ptr< CFunctionHook >& dst, auto*& orig )
            {
                dst = mgr->register_function_hook( name, vfunc_addr( obj, slot ), fn );
                if ( dst == nullptr || dst->create() == CHook::FAILED ) return false;
                using fn_t = std::remove_pointer_t< std::remove_reference_t< decltype( orig ) > >;
                orig = dst->get_original< fn_t >();
                return orig != nullptr;
            };
            bool ok = true;
            ok = ok && reg( "ms::create_ps", ms_device, slot_create_ps,
                     reinterpret_cast< uint64_t >( &hk_create_pixel_shader ),
                     hk_create_ps, orig_create_ps );
            ok = ok && reg( "ms::ps_set", ms_context, slot_ps_set_shader,
                     reinterpret_cast< uint64_t >( &hk_ps_set_shader ),
                     hk_ps_set, orig_ps_set );
            ok = ok && reg( "ms::ps_srv", ms_context, slot_ps_set_srv,
                     reinterpret_cast< uint64_t >( &hk_ps_set_srv ),
                     hk_ps_srv, orig_ps_srv );
            ok = ok && reg( "ms::ps_cb", ms_context, slot_ps_set_cb,
                     reinterpret_cast< uint64_t >( &hk_ps_set_cb ),
                     hk_ps_cb, orig_ps_cb );
            ok = ok && reg( "ms::ps_cb1", ms_context, slot_ps_set_cb1,
                     reinterpret_cast< uint64_t >( &hk_ps_set_cb1 ),
                     hk_ps_cb1, orig_ps_cb1 );
            ok = ok && reg( "ms::om_rt", ms_context, slot_om_set_rt,
                     reinterpret_cast< uint64_t >( &hk_om_set_rt ),
                     hk_om_rt, orig_om_rt );
            ok = ok && reg( "ms::om_rt_uav", ms_context, slot_om_set_rt_uav,
                     reinterpret_cast< uint64_t >( &hk_om_set_rt_uav ),
                     hk_om_rt_uav, orig_om_rt_uav );
            ok = ok && reg( "ms::draw_i", ms_context, slot_draw_indexed,
                     reinterpret_cast< uint64_t >( &hk_draw_indexed ),
                     hk_draw_i_hk, orig_draw_i );
            ok = ok && reg( "ms::draw", ms_context, slot_draw,
                     reinterpret_cast< uint64_t >( &hk_draw ),
                     hk_draw_hk, orig_draw );
            ok = ok && reg( "ms::upd_sub", ms_context, slot_update_sub,
                     reinterpret_cast< uint64_t >( &hk_update_sub ),
                     hk_upd_sub, orig_update_sub );
            ok = ok && reg( "ms::upd_sub1", ms_context, slot_update_sub1,
                     reinterpret_cast< uint64_t >( &hk_update_sub1 ),
                     hk_upd_sub1, orig_update_sub1 );
            if ( ok )
            {
                for ( auto* h : { &hk_create_ps, &hk_ps_set, &hk_ps_srv, &hk_ps_cb,
                                  &hk_ps_cb1, &hk_om_rt, &hk_om_rt_uav, &hk_draw_i_hk,
                                  &hk_draw_hk, &hk_upd_sub, &hk_upd_sub1 } )
                {
                    if ( ( *h )->hook() != CHook::HOOKED ) ok = false;
                }
            }
            if ( !ok )
            {
                for ( auto* h : { &hk_create_ps, &hk_ps_set, &hk_ps_srv, &hk_ps_cb,
                                  &hk_ps_cb1, &hk_om_rt, &hk_om_rt_uav, &hk_draw_i_hk,
                                  &hk_draw_hk, &hk_upd_sub, &hk_upd_sub1 } )
                {
                    if ( *h != nullptr ) ( *h )->unhook();
                }
                CCore::g_instance->error( "mirror_shadows: falha ao instalar hooks d3d11" );
                return false;
            }
            ms_hooks_done.store( true, std::memory_order_release );
            CCore::g_instance->info( "mirror_shadows: 11 hooks d3d11 ativos" );
            if ( !create_pass() )
                CCore::g_instance->error( "mirror_shadows: falha ao criar recursos do passe" );
            return true;
        }
    }

    bool enabled() { return ms_enabled.load( std::memory_order_acquire ); }

    void set_enabled( const bool on )
    {
        ms_enabled.store( on && ms_hooks_done.load( std::memory_order_acquire ),
                          std::memory_order_release );
    }

    void on_device_ready( ID3D11Device* device, ID3D11DeviceContext* context )
    {
        ms_device = device;
        ms_context = context;
        set_enabled( false );
    }

    void on_device_lost()
    {
        ms_device = nullptr;
        ms_context = nullptr;
        ms_cur_view = view_unknown;
        ms_bound_ps = nullptr;
        ms_main_area = 0;
        std::lock_guard lk( ms_mtx );
        ms_rtv_kind.clear();
        ms_rtv_dims.clear();
        ms_rtv_sizes_seen.clear();
        ms_srv_is_depth.clear();
        ms_depth_srv_views.clear();
        ms_dsv_sizes_seen.clear();
        for ( auto& b : ms_ps_cb ) b = nullptr;
        for ( auto& [ r, s ] : ms_tex_srv )
            if ( s != nullptr ) s->Release();
        ms_tex_srv.clear();
        ms_tex_ms.clear();
        if ( ms_sun_srv != nullptr ) { ms_sun_srv->Release(); ms_sun_srv = nullptr; }
        ms_mirror_rtv = nullptr;
        if ( ms_mirror_dsv != nullptr ) { ms_mirror_dsv->Release(); ms_mirror_dsv = nullptr; }
        if ( ms_mirror_depth != nullptr ) { ms_mirror_depth->Release(); ms_mirror_depth = nullptr; }
        for ( auto& p : ms_rtv_depth ) if ( p.second != nullptr ) p.second->Release();
        ms_rtv_depth.clear();
        ms_cb0 = nullptr;
        if ( ms_defctx != nullptr ) { ms_defctx->Release(); ms_defctx = nullptr; }
        if ( ms_vs != nullptr ) { ms_vs->Release(); ms_vs = nullptr; }
        if ( ms_ps_shadow != nullptr ) { ms_ps_shadow->Release(); ms_ps_shadow = nullptr; }
        if ( ms_ps_ms != nullptr ) { ms_ps_ms->Release(); ms_ps_ms = nullptr; }
        if ( ms_cb_mats != nullptr ) { ms_cb_mats->Release(); ms_cb_mats = nullptr; }
        if ( ms_smp != nullptr ) { ms_smp->Release(); ms_smp = nullptr; }
        if ( ms_blend != nullptr ) { ms_blend->Release(); ms_blend = nullptr; }
        if ( ms_ds_off != nullptr ) { ms_ds_off->Release(); ms_ds_off = nullptr; }
        if ( ms_rs != nullptr ) { ms_rs->Release(); ms_rs = nullptr; }
        if ( ms_staging != nullptr ) { ms_staging->Release(); ms_staging = nullptr; }
        ms_staging_size = 0;
    }
}
