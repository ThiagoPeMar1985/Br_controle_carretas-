#include "trailer_manipulation.hpp"
#include "trailer_shared.hpp"
#include "trailer_coupling_internal.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <intrin.h>
#include <utility>
#include <vector>

#include "imgui.h"

#include "common/scssdk_telemetry_truck_common_channels.h"

#include "core.hpp"
#include "hooks/function_hook.hpp"
#include "memory/memory_utils.hpp"
#include "prism/common.hpp"
#include "prism/offsets.hpp"
#include "prism/functions.hpp"
#include "settings/settings.hpp"

namespace br_carretas
{

    tp_slot_t tp_log[ 16 ] = {};
    int tp_n = 0;
    bool tp_active = false;
    float3_t tp_snap[ max_trailers ] = {};
    quat_t tp_snap_q[ max_trailers ] = {};
    bool tp_snap_ok[ max_trailers ] = {};

    int tp_cooldown = 0;
    int tp_block_watch = 0;

    bool in_actor_tp = false;

    hook_xform_t anchor_xform[ max_trailers ]{};
    hook_xform_t anchor_home[ max_trailers ]{};
    bool anchor_valid[ max_trailers ] = {};
    int anchor_fixes[ max_trailers ] = {};
    bool anchor_settling[ max_trailers ] = {};
    int anchor_settle[ max_trailers ] = {};
    int anchor_age[ max_trailers ] = {};
    int anchor_delay[ max_trailers ] = {};

    void* anchor_prev_slave[ max_trailers ] = {};
    bool anchor_prev_slave_j[ max_trailers ] = {};
    bool record_tried[ max_trailers ] = {};
    int record_retry[ max_trailers ] = {};
    uint8_t record_quiet[ max_trailers ] = {};
    bool record_mgr_logged[ max_trailers ] = {};

    parked_record_factory_fn* parked_record_factory = nullptr;
    void** parked_record_mgr = nullptr;

    bool rig_armed = false;
    uint32_t rig_restore_delay = 0;
    hook_xform_t rig_truck_xform{};
    bool rig_truck_valid = false;
    uint8_t rig_replay_a3 = 0;
    uint8_t rig_replay_a4 = 0;

    bool rig_force_restore = false;

    // 119 - checkbox "Sistema de Desacoplamento" na aba Carretas
    void render_cargo_restore_option()
    {
        ImGui::SeparatorText( "Carga separada" );
        bool cargo_restore = settings::g_settings.cargo_restore;
        if ( ui::toggle_switch( "##cargo_restore", &cargo_restore ) )
        {
            settings::g_settings.cargo_restore = cargo_restore;
            settings::save();
        }
        ImGui::SameLine();
        ImGui::TextWrapped( "Sistema de Desacoplamento" );
        ImGui::TextWrapped(
            "Ative para usar o sistema de desacoplamento/acoplamento. Ligado, o jogo não teleporta "
            "na câmera 0 (Ctrl+F9) nem ao carregar/descarregar - as carretas separadas ficam presas "
            "no lugar. Desligado, engate, desengate, teleporte, carga e descarga voltam ao nativo do "
            "jogo. Para teleportar a outro lugar, desligue, teleporte e ligue de novo." );
    }

    // 120 - fotografa o transform do caminhão antes do teleporte
    void snapshot_rig()
    {
        rig_truck_valid = false;
        if ( auto* game_actor = CCore::g_instance->get_game_actor() )
        {
            void* truck = prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck );
            rig_truck_valid = truck != nullptr && hook_world( truck, rig_truck_xform );
        }
    }

    using trailer_state_apply_fn = void __fastcall( void* /*record*/ );
    // 121 - hook: aplica o record de estado na carreta (doca)
    void __fastcall hk_trailer_state_apply( void* record )
    {

        if ( !settings::g_settings.cargo_restore || load_game_active() )
        {
            trailer_state_apply_hook->get_original< trailer_state_apply_fn >()( record );
            return;
        }
        void* trailer = record != nullptr
            ? prism::offsets::field< void* >( record, 0xB8 ) : nullptr;
        __try
        {
            CCore::g_instance->info(
                "rebuild: state_apply trailer={:p} canon={} junta={:p} slave={:p}",
                trailer, canon_index_of( trailer ), joint( trailer ),
                trailer != nullptr && readable_ptr( trailer )
                    ? prism::offsets::field< void* >( trailer, prism::offsets::trailer_slave )
                    : nullptr );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        if ( trailer != nullptr && is_plugin_detached( trailer ) )
        {
            CCore::g_instance->info( "trailer state apply skipped: {:p} is plugin-detached", trailer );
            return;
        }

        if ( tp_cooldown > 0 ) return;
        trailer_state_apply_hook->get_original< trailer_state_apply_fn >()( record );
    }

    using trailer_teleport_fn = void __fastcall( void* /*trailer*/, void* /*transform*/ );
    // 122 - hook: teleporte por-carreta - recusa peça estacionada
    void __fastcall hk_trailer_teleport( void* self, void* transform )
    {

        if ( !settings::g_settings.cargo_restore || load_game_active() )
        {
            teleport_safe( self, transform );
            return;
        }

        if ( settings::g_settings.cargo_restore && self != nullptr && is_plugin_detached( self ) &&
             joint( self ) == nullptr && in_actor_tp )
        {
            CCore::g_instance->info( "trailer teleport skipped: {:p} is plugin-detached", self );
            return;
        }

        if ( self != nullptr && is_plugin_detached( self ) &&
             joint( self ) == nullptr )
        {
            const int ci = canon_index_of( self );
            if ( ci >= 0 && anchor_valid[ ci ] )
            {
                anchor_valid[ ci ] = false;
                anchor_settling[ ci ] = false;
                anchor_delay[ ci ] = 0;
            }
        }

        if ( self != nullptr && joint( self ) != nullptr )
        {
            prism::offsets::field< uint8_t >( self, prism::offsets::trailer_parked ) = 0;
            prism::offsets::field< uint8_t >( self, prism::offsets::trailer_parked_registered ) = 0;
        }

        if ( canon_age < 90 )
        {
            teleport_safe( self, transform );
            return;
        }
        const float* dst = static_cast< const float* >( transform );

        float3_t corrected{};
        bool do_fix = false;
        void* parent = self != nullptr
            ? prism::offsets::field< void* >( self, prism::offsets::trailer_parent ) : nullptr;
        if ( dst != nullptr && self != nullptr && joint( self ) != nullptr && tp_active )
        {
            const int ti = canon_index_of( self );
            const int pi = canon_index_of( parent );

            for ( int i = tp_n; i-- > 0; )
            {
                if ( tp_log[ i ].t != parent ) continue;
                const float ddx = dst[ 0 ] - tp_log[ i ].orig.x;
                const float ddz = dst[ 2 ] - tp_log[ i ].orig.z;

                const float hdx = dst[ 0 ] - tp_log[ 0 ].orig.x;
                const float hdz = dst[ 2 ] - tp_log[ 0 ].orig.z;
                if ( ( ddx * ddx + ddz * ddz < 1.f || hdx * hdx + hdz * hdz < 1.f ) &&
                     ti >= 0 && pi >= 0 && tp_snap_ok[ ti ] && tp_snap_ok[ pi ] )
                {

                    corrected = {
                        tp_log[ i ].dst.x + ( tp_snap[ ti ].x - tp_snap[ pi ].x ),
                        dst[ 1 ],
                        tp_log[ i ].dst.z + ( tp_snap[ ti ].z - tp_snap[ pi ].z ) };
                    do_fix = true;
                }
                break;
            }
        }
        if ( dst != nullptr && tp_active && tp_n < 16 )
        {
            tp_log[ tp_n ].t = self;
            tp_log[ tp_n ].orig = { dst[ 0 ], dst[ 1 ], dst[ 2 ] };
            tp_log[ tp_n ].dst = do_fix ? corrected : tp_log[ tp_n ].orig;
            ++tp_n;
        }

        if ( do_fix )
        {
            for ( uint32_t j = 0; j < max_trailers && canon[ j ] != nullptr; ++j )
            {
                void* other = canon[ j ];
                if ( other == self || !readable_ptr( other ) ) continue;
                hook_xform_t ox{};
                if ( !hook_world( other, ox ) ) continue;
                const float dx = ox.pos.x - corrected.x;
                const float dz = ox.pos.z - corrected.z;
                if ( dx * dx + dz * dz < 4.f * 4.f )
                {
                    CCore::g_instance->info( "trailer teleport {:p}: corrected slot occupied "
                        "by c{} ({:.1f}m) - keeping the game's slot", self, j,
                        std::sqrt( dx * dx + dz * dz ) );
                    do_fix = false;
                    break;
                }
            }
        }

        if ( do_fix )
        {
            hook_xform_t fix = *static_cast< const hook_xform_t* >( transform );
            fix.pos = corrected;
            teleport_safe( self, &fix );
            CCore::g_instance->info( "trailer teleport {:p}: re-seated at corrected slot "
                "({:.1f},{:.1f},{:.1f})", self, corrected.x, corrected.y, corrected.z );
            return;
        }
        teleport_safe( self, transform );
    }

    using actor_teleport_fn = void __fastcall( void* /*actor*/, void* /*arg*/, uint8_t, uint8_t );

    // 123 - assenta a formação após o teleporte de ator
    void settle_all_members()
    {
        for ( int i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            void* t = canon[ i ];

            if ( !readable_ptr( t ) || joint( t ) == nullptr || !trailer_is_live( t ) ) continue;

            prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked ) = 0;
            prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) = 0;
            void* parent = prism::offsets::field< void* >( t, prism::offsets::trailer_parent );
            const int pi = canon_index_of( parent );
            if ( pi < 0 || !tp_snap_ok[ i ] || !tp_snap_ok[ pi ] ) continue;
            hook_xform_t pt{}, tt{};
            if ( !hook_world( parent, pt ) || !hook_world( t, tt ) ) continue;
            const float3_t world_delta{
                tp_snap[ i ].x - tp_snap[ pi ].x,
                tp_snap[ i ].y - tp_snap[ pi ].y,
                tp_snap[ i ].z - tp_snap[ pi ].z };
            const quat_t inverse_parent{
                tp_snap_q[ pi ].w, -tp_snap_q[ pi ].x,
                -tp_snap_q[ pi ].y, -tp_snap_q[ pi ].z };
            const float3_t local_delta = quat_rot( inverse_parent, world_delta );
            const float3_t rotated_delta = quat_rot( pt.quat, local_delta );
            const float wx = pt.pos.x + rotated_delta.x;
            const float wz = pt.pos.z + rotated_delta.z;
            const float ex = tt.pos.x - wx;
            const float ez = tt.pos.z - wz;
            if ( ex * ex + ez * ez < 0.5f * 0.5f ) continue;
            hook_xform_t fix = tt;
            fix.pos.x = wx;
            fix.pos.y = pt.pos.y;
            fix.pos.z = wz;
            using teleport_fn_t = void __fastcall( void*, void* );
            teleport_safe( t, &fix );
            CCore::g_instance->info(
                "teleport settle: {:p} re-seated at formation slot ({:.1f}m off)",
                t, std::sqrt( ex * ex + ez * ez ) );
        }
    }
    // 124 - hook: teleporte do ator (conjunto inteiro)
    void __fastcall hk_actor_teleport( void* self, void* arg, uint8_t a3, uint8_t a4 )
    {
        actor_tp_ms = steady_ms();

        if ( !settings::g_settings.cargo_restore || load_game_active() )
        {
            rig_armed = false;
            actor_teleport_hook->get_original< actor_teleport_fn >()( self, arg, a3, a4 );
            return;
        }

        if ( canon_age < 90 )
        {
            actor_teleport_hook->get_original< actor_teleport_fn >()( self, arg, a3, a4 );
            return;
        }
        if ( block_camera_zero_teleport( arg ) ) return;
        if ( arg != nullptr && readable_ptr( arg ) )
        {
            const auto* req = static_cast< const hook_xform_t* >( arg );
            hook_xform_t cur{};
            void* truck = nullptr;
            if ( auto* game_actor = CCore::g_instance->get_game_actor() )
                truck = prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck );
            if ( truck != nullptr && hook_world( truck, cur ) )
            {
                const float dx = req->pos.x - cur.pos.x;
                const float dz = req->pos.z - cur.pos.z;
                const float dist = std::sqrt( dx * dx + dz * dz );
                const float dot = std::fabs( req->quat.w * cur.quat.w + req->quat.x * cur.quat.x +
                                             req->quat.y * cur.quat.y + req->quat.z * cur.quat.z );
                const float deg = 2.f * std::acos( dot > 1.f ? 1.f : dot ) * 57.29578f;

                if ( dist < 3000.f && settings::g_settings.cargo_restore )
                {
                    bool any_detached = false;
                    for ( void* d : plugin_detached )
                        if ( d != nullptr ) { any_detached = true; break; }
                    for ( bool f : detached_idx ) any_detached |= f;
                    if ( any_detached )
                    {
                        cargo_seq_ms = steady_ms();
                        cargo_respawn_done = false;
                        snapshot_cargo_graph();
                    }
                }
                const bool block = settings::g_settings.cargo_restore && dist < 3000.f;
                CCore::g_instance->info(
                    "actor teleport request: {:.1f}m, {:.1f}deg turn, a3={} a4={} -> {}",
                    dist, deg, a3, a4, block ? "BLOCKED" : "passed" );
                dump_chain( "pre-actor-tp" );
                if ( block )
                {
                    tp_block_watch = 120;
                    carry_arm_tick = GetTickCount64();
                    return;
                }
            }
        }
        bool has_detached_slots = rig_armed;
        for ( bool detached : detached_idx ) has_detached_slots |= detached;

        if ( !settings::g_settings.cargo_restore || !has_detached_slots )
        {
            if ( !settings::g_settings.cargo_restore || load_game_active() ) rig_armed = false;
            if ( has_detached_slots ) sever_parked_claims();
            tp_n = 0;
            tp_active = true;
            for ( int i = 0; i < max_trailers; ++i )
            {
                tp_snap_ok[ i ] = false;
                if ( canon[ i ] == nullptr || !readable_ptr( canon[ i ] ) ) continue;
                hook_xform_t xf{};
                if ( hook_world( canon[ i ], xf ) ) { tp_snap[ i ] = xf.pos; tp_snap_q[ i ] = xf.quat; tp_snap_ok[ i ] = true; }
            }
            in_actor_tp = true;
            actor_teleport_hook->get_original< actor_teleport_fn >()( self, arg, a3, a4 );
            in_actor_tp = false;
            settle_all_members();
            restore_parked_claims();
            tp_active = false;
            tp_cooldown = 90;
            return;
        }

        tp_n = 0;

        tp_active = false;

        sever_parked_claims();

        for ( int i = 0; i < max_trailers; ++i )
        {
            tp_snap_ok[ i ] = false;
            if ( canon[ i ] == nullptr || !readable_ptr( canon[ i ] ) ) continue;
            hook_xform_t xf{};
            if ( hook_world( canon[ i ], xf ) )
            {
                tp_snap[ i ] = xf.pos;
                tp_snap_q[ i ] = xf.quat;
                tp_snap_ok[ i ] = true;
            }
        }

        const bool fresh = !rig_armed;
        if ( fresh )
        {
            snapshot_rig();
        }
        in_actor_tp = true;
        actor_teleport_hook->get_original< actor_teleport_fn >()( self, arg, a3, a4 );
        in_actor_tp = false;
        settle_all_members();
        restore_parked_claims();
        tp_active = false;
        tp_cooldown = 90;
        if ( !rig_truck_valid ) return;
        if ( auto* game_actor = CCore::g_instance->get_game_actor() )
        {
            void* truck = prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck );
            hook_xform_t now{};
            if ( truck != nullptr && hook_world( truck, now ) )
            {
                const float dx = now.pos.x - rig_truck_xform.pos.x;
                const float dz = now.pos.z - rig_truck_xform.pos.z;

                bool any_detached = false;
                bool any_displaced = false;
                for ( int i = 0; i < max_trailers; ++i )
                {
                    if ( !detached_idx[ i ] ) continue;
                    any_detached = true;

                    void* d = canon[ i ];
                    if ( d == nullptr || !readable_ptr( d ) ) continue;
                    if ( joint( d ) != nullptr ) { any_displaced = true; break; }
                    if ( parked_xform_valid[ i ] )
                    {
                        hook_xform_t dx2{};
                        if ( hook_world( d, dx2 ) )
                        {
                            const float mx = dx2.pos.x - parked_xform[ i ].pos.x;
                            const float mz = dx2.pos.z - parked_xform[ i ].pos.z;
                            if ( mx * mx + mz * mz > 2.f * 2.f ) { any_displaced = true; break; }
                        }
                    }
                }
                if ( any_detached && any_displaced && dx * dx + dz * dz < 200.f * 200.f )
                {

                    tp_cooldown = 90;
                    if ( fresh )
                    {
                        rig_armed = true;
                        rig_restore_delay = 60;
                        rig_replay_a3 = a3;
                        rig_replay_a4 = a4;
                        CCore::g_instance->info( "actor teleported ~{:.1f}m - rig restore armed",
                            std::sqrt( dx * dx + dz * dz ) );
                    }
                }
            }
        }
    }

    std::pair< void*, void* > trailer_actors[ max_trailers ] = {};

    void* provider_vtbl = nullptr;

    // 125 - acha o objeto-ator da carreta
    void* find_trailer_actor( void* trailer, void* game_actor )
    {
        if ( trailer == nullptr || game_actor == nullptr ) return nullptr;
        for ( uint32_t s = 0; s < 16; ++s )
        {
            void* entry = reinterpret_cast< uint8_t* >( game_actor ) + 0x1D38 + s * 0x28;
            if ( !readable_ptr( reinterpret_cast< uint8_t* >( entry ) + 8 ) ) break;
            void* actor = *reinterpret_cast< void** >( entry );
            if ( !plausible_object( actor ) ) continue;
            for ( uint32_t bo = 8; bo < 0x400; bo += 8 )
            {
                if ( prism::offsets::field< void* >( actor, bo ) == trailer )
                {
                    return actor;
                }
            }
        }

        for ( uint32_t i = 0; i < trailer_count; ++i )
        {
            if ( trailers[ i ] != trailer ) continue;
            void* entry = reinterpret_cast< uint8_t* >( game_actor ) + 0x1D38 + i * 0x28;
            void* actor = *reinterpret_cast< void** >( entry );
            if ( plausible_object( actor ) )
            {
                return actor;
            }
            break;
        }

        for ( uint32_t i = 0; i < max_trailers; ++i )
        {
            if ( trailer_actors[ i ].first == trailer )
            {
                void* cached = trailer_actors[ i ].second;
                return plausible_object( cached ) ? cached : nullptr;
            }
        }

        if ( provider_vtbl != nullptr )
        {
            auto actor_at = [ & ]( void* obj ) -> void*
            {
                if ( obj == nullptr || !plausible_object( obj ) ||
                    !readable_ptr( reinterpret_cast< uint8_t* >( obj ) + 0x1F0 ) )
                {
                    return nullptr;
                }
                void* prov = prism::offsets::field< void* >( obj, 0x1F0 );
                return prov != nullptr && plausible_object( prov ) &&
                    *reinterpret_cast< void** >( prov ) == provider_vtbl ? obj : nullptr;
            };
            for ( uintptr_t off = 0x100; off < 0x2000; off += 8 )
            {
                if ( !readable_ptr( reinterpret_cast< uint8_t* >( trailer ) + off ) ) continue;
                if ( void* a = actor_at( prism::offsets::field< void* >( trailer, off ) ) )
                {
                    return a;
                }
            }
            for ( uintptr_t off = 0x1C00; off < 0x3000; off += 8 )
            {
                if ( !readable_ptr( reinterpret_cast< uint8_t* >( game_actor ) + off ) ) continue;
                void* a = actor_at( prism::offsets::field< void* >( game_actor, off ) );
                if ( a == nullptr ) continue;
                return a;
            }
        }
        return nullptr;
    }

    // 126 - amostra a vtable do provider de obstáculo
    void sample_provider_vtbl( void* game_actor )
    {
        if ( provider_vtbl != nullptr || game_actor == nullptr ) return;
        void* actor = prism::offsets::field< void* >( game_actor, 0x1D38 );
        if ( !plausible_object( actor ) ||
            !readable_ptr( reinterpret_cast< uint8_t* >( actor ) + 0x1F0 ) )
        {
            return;
        }
        void* provider = prism::offsets::field< void* >( actor, 0x1F0 );
        if ( provider != nullptr && plausible_object( provider ) &&
            plausible_vfunc( provider, 0x28 / 8 ) && plausible_vfunc( provider, 0x30 / 8 ) )
        {
            provider_vtbl = *reinterpret_cast< void** >( provider );
        }
    }

    // 127 - acha o provider de obstáculo na carreta
    void* find_trailer_provider( void* trailer )
    {
        if ( trailer == nullptr || provider_vtbl == nullptr ) return nullptr;
        auto scan = [ & ]( void* obj, uintptr_t end ) -> void*
        {
            if ( obj == nullptr ) return nullptr;
            for ( uintptr_t off = 0; off < end; off += 8 )
            {
                if ( !readable_ptr( reinterpret_cast< uint8_t* >( obj ) + off ) ) continue;
                void* cand = *reinterpret_cast< void** >( reinterpret_cast< uint8_t* >( obj ) + off );
                if ( cand != nullptr && plausible_object( cand ) &&
                    *reinterpret_cast< void** >( cand ) == provider_vtbl )
                {
                    return cand;
                }
            }
            return nullptr;
        };
        if ( void* p = scan( trailer, 0x1400 ) ) return p;
        return scan( prism::offsets::field< void* >( trailer, prism::offsets::trailer_parked_state ), 0x800 );
    }

    // 128 - cacheia carreta→ator
    void cache_trailer_actor( void* trailer, void* game_actor )
    {
        if ( trailer == nullptr ) return;
        sample_provider_vtbl( game_actor );
        void* actor = find_trailer_actor( trailer, game_actor );
        for ( uint32_t i = 0; i < max_trailers; ++i )
        {
            if ( trailer_actors[ i ].first == trailer || trailer_actors[ i ].first == nullptr )
            {
                trailer_actors[ i ] = { trailer, actor };
                return;
            }
        }
    }

    // 129 - filtro SEH da fábrica de parked-record
    int factory_fault_filter( uint32_t i, EXCEPTION_POINTERS* ep )
    {
        const auto rip = ep != nullptr && ep->ContextRecord != nullptr
            ? ep->ContextRecord->Rip : 0;
        const auto base = reinterpret_cast< uint64_t >( GetModuleHandle( nullptr ) );
        CCore::g_instance->warning(
            "parked record lookup faulted (função 129) for c{} at exe+0x{:X} code=0x{:X}",
            i, rip >= base ? rip - base : rip,
            ep != nullptr && ep->ExceptionRecord != nullptr
                ? ep->ExceptionRecord->ExceptionCode : 0 );
        return EXCEPTION_EXECUTE_HANDLER;
    }

    // 302 - elos da lista de estacionados do jogo (next/prev/indice) -
    // a ordem REAL que os claims precisam seguir
    void dump_record_links()
    {
        for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            void* t = canon[ i ];
            void* rec = t != nullptr && readable_ptr( t )
                ? prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) : nullptr;
            if ( rec == nullptr || !readable_ptr( rec ) ) continue;
            std::string fields;
            for ( uint32_t off = 0; off < 0x198; off += 8 )
            {
                if ( !readable_ptr( static_cast< uint8_t* >( rec ) + off ) ) break;
                void* v = prism::offsets::field< void* >( rec, off );
                if ( v == nullptr ) continue;
                const int ci = canon_index_of( v );
                if ( ci >= 0 ) { fields += fmt::format( " +0x{:X}=c{}", off, ci ); continue; }
                for ( uint32_t j = 0; j < max_trailers && canon[ j ] != nullptr; ++j )
                {
                    void* rj = readable_ptr( canon[ j ] )
                        ? prism::offsets::field< void* >( canon[ j ], prism::offsets::trailer_parked_state ) : nullptr;
                    if ( rj != nullptr && v == rj ) { fields += fmt::format( " +0x{:X}=rec{}", off, j ); break; }
                }
                // os campos float: candidatos a posicao (coordenadas do mundo
                // tem magnitude > 1000) - o conteudo que o despejo de ponteiros
                // nao enxerga
                const float f0 = prism::offsets::field< float >( rec, off );
                const float f1 = prism::offsets::field< float >( rec, off + 4 );
                if ( f0 > 1000.0f || f0 < -1000.0f || f1 > 1000.0f || f1 < -1000.0f )
                    fields += fmt::format( " +0x{:X}=f({:.1f},{:.1f})", off, f0, f1 );
            }
            CCore::g_instance->info( "  record c{} {:p}:{}", i, rec, fields );
        }
    }

    // 290 - despejo unico de memoria dos veiculos para analise offline
    // (leitura pura - o arquivo permite comparar estados sem testar em jogo)
    void memdump_write_obj( FILE* f, const char* tag, void* obj )
    {
        if ( obj == nullptr || !readable_ptr( obj ) )
        {
            fprintf( f, "\n== %s %p (ilegivel)\n", tag, obj );
            return;
        }
        fprintf( f, "\n== %s %p\n", tag, obj );
        for ( uint32_t off = 0; off < 0x1400; off += 32 )
        {
            if ( !readable_ptr( static_cast< uint8_t* >( obj ) + off ) ||
                 !readable_ptr( static_cast< uint8_t* >( obj ) + off + 31 ) )
            {
                fprintf( f, "  +0x%04X: <fim do mapeamento>\n", off );
                break;
            }
            fprintf( f, "  +0x%04X:", off );
            for ( uint32_t k = 0; k < 32; ++k )
                fprintf( f, " %02X", static_cast< const uint8_t* >( obj )[ off + k ] );
            fprintf( f, "\n" );
        }
    }

    // 303 - despeja game_actor, caminhão e carretas no memdump (uma vez)
    void memdump_world()
    {
        static bool done = false;
        if ( done ) return;
        done = true;
        const char* profile = getenv( "USERPROFILE" );
        std::string path = std::string( profile != nullptr ? profile : "." ) +
            "\\Documents\\Euro Truck Simulator 2\\br_carretas_memdump.txt";
        FILE* f = fopen( path.c_str(), "w" );
        if ( f == nullptr ) return;
        fprintf( f, "memdump br_carretas - leitura pura dos veiculos\n" );
        void* mgr252 = readable_ptr( parked_record_mgr ) ? *parked_record_mgr : nullptr;
        fprintf( f, "parked mgr (sentinel 252) = %p\n", mgr252 );
        const uint64_t base = reinterpret_cast< uint64_t >( GetModuleHandle( nullptr ) );
        fprintf( f, "parked mgr (factory exe+0x3715010) = %p\n",
            *reinterpret_cast< void** >( base + 0x3715010 ) );
        if ( auto* ga = CCore::g_instance->get_game_actor() )
        {
            memdump_write_obj( f, "game_actor", ga );
            memdump_write_obj( f, "truck",
                readable_ptr( ga ) ? prism::offsets::field< void* >( ga, prism::offsets::game_actor_truck ) : nullptr );
        }
        for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            char tag[ 16 ];
            sprintf( tag, "trailer%d", i );
            memdump_write_obj( f, tag, canon[ i ] );
        }
        fclose( f );
        CCore::g_instance->info( "memdump escrito: {}", path );
    }

    // 130 - log do registro de parked do jogo
    void dump_native_registry()
    {
        void* mgr = readable_ptr( parked_record_mgr ) ? *parked_record_mgr : nullptr;
        CCore::g_instance->info( "  registry: global at {:p} (exe+0x{:X}) readable={} raw={:p}",
            static_cast< void* >( parked_record_mgr ),
            reinterpret_cast< uint64_t >( parked_record_mgr ) -
                reinterpret_cast< uint64_t >( GetModuleHandle( nullptr ) ),
            readable_ptr( parked_record_mgr ), mgr );
        __try
        {
            if ( mgr == nullptr || readable_span( mgr, 0x750 ) < 0x750 )
            {
                CCore::g_instance->info( "  registry: parked-record manager {:p} (none)", mgr );
            }
            else
            {
                void** it = prism::offsets::field< void** >( mgr, 0x740 );
                const uint64_t n = prism::offsets::field< uint64_t >( mgr, 0x748 );
                CCore::g_instance->info( "  registry: manager {:p} records={}", mgr, n );
                if ( it != nullptr && n < 0x40 && readable_span( it, n * sizeof( void* ) ) >= n * sizeof( void* ) )
                {
                    for ( uint64_t k = 0; k < n; ++k )
                    {
                        void* rec = it[ k ];
                        void* owner = rec != nullptr && readable_ptr( rec )
                            ? prism::offsets::field< void* >( rec, 0x178 ) : nullptr;
                        CCore::g_instance->info( "    record {:p} -> trailer {:p} (c{})",
                            rec, owner, canon_index_of( owner ) );
                    }
                }
            }
            dump_record_links();
            if ( auto* game_actor = CCore::g_instance->get_game_actor() )
            {
                for ( uint32_t s = 0; s < 8; ++s )
                {
                    void* entry = reinterpret_cast< uint8_t* >( game_actor ) + 0x1D38 + s * 0x28;
                    if ( !readable_ptr( reinterpret_cast< uint8_t* >( entry ) + 8 ) ) break;
                    void* actor = *reinterpret_cast< void** >( entry );
                    CCore::g_instance->info( "  actor slot {}: {:p}{}", s, actor,
                        actor != nullptr && plausible_object( actor ) ? "" : " (empty)" );
                }
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER )
        {
            CCore::g_instance->warning( "registry dump faulted (função 130)" );
        }
    }

    // 131 - carreta está na lista de parked-records
    bool parked_record_listed( void* t )
    {
        void* mgr = readable_ptr( parked_record_mgr ) ? *parked_record_mgr : nullptr;
        if ( mgr == nullptr ) return false;
        __try
        {
            void** it = readable_span( mgr, 0x750 ) >= 0x750
                ? prism::offsets::field< void** >( mgr, 0x740 ) : nullptr;
            const uint64_t n = it != nullptr
                ? prism::offsets::field< uint64_t >( mgr, 0x748 ) : 0;
            if ( it == nullptr || n == 0 || n >= 0x1000 ||
                 readable_span( it, n * sizeof( void* ) ) < n * sizeof( void* ) )
                return false;
            for ( uint64_t k = 0; k < n; ++k )
            {
                if ( it[ k ] != nullptr && readable_ptr( it[ k ] ) &&
                     prism::offsets::field< void* >( it[ k ], 0x178 ) == t )
                    return true;
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return false;
    }

    // 132 - tira a carreta da lista de parked-records
    void parked_record_unlist( void* t )
    {
        __try
        {
            void* mgr = readable_ptr( parked_record_mgr ) ? *parked_record_mgr : nullptr;
            void** it = mgr != nullptr && readable_span( mgr, 0x750 ) >= 0x750
                ? prism::offsets::field< void** >( mgr, 0x740 ) : nullptr;
            auto* nrec = it != nullptr
                ? &prism::offsets::field< uint64_t >( mgr, 0x748 ) : nullptr;
            if ( nrec == nullptr || *nrec == 0 || *nrec >= 0x1000 ||
                 readable_span( it, *nrec * sizeof( void* ) ) < *nrec * sizeof( void* ) )
                return;
            for ( uint64_t k = 0; k < *nrec; ++k )
            {
                if ( it[ k ] != nullptr && readable_ptr( it[ k ] ) &&
                     prism::offsets::field< void* >( it[ k ], 0x178 ) == t )
                {
                    std::memmove( it + k, it + k + 1, ( *nrec - k - 1 ) * sizeof( void* ) );
                    --*nrec;
                    --k;
                }
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
    }

    void* lane_containers[ 128 ] = {};
    uint64_t lane_cont_max[ 128 ] = {};
    void* lane_nodes[ 64 ] = {};
    struct lane_node_cache_t { void* node; void* container; };
    lane_node_cache_t lane_known_nodes[ 16 ] = {};
    uint32_t lane_prune_frames = 0;
    uint32_t lane_prune_idle = 0;
    alignas( 64 ) uint8_t lane_dead_owner[ 0x200 ] = {};
    alignas( 64 ) uint8_t lane_fake_element[ 0x200 ] = {};

    // 133 - elemento de lane-obstacle está morto
    bool lane_element_dead( void* el )
    {
        if ( el == nullptr ) return true;
        bool dead = false;
        __try
        {
            void* owner = *reinterpret_cast< void** >( static_cast< uint8_t* >( el ) + 0x88 );
            if ( owner == nullptr || owner == lane_dead_owner ) return true;
            ( void )*reinterpret_cast< const volatile uint8_t* >(
                static_cast< const uint8_t* >( owner ) + 0x10 );
            void* record = *reinterpret_cast< void** >( static_cast< uint8_t* >( el ) + 0x80 );
            if ( record != nullptr )
            {
                const auto vtbl = *reinterpret_cast< const uint64_t* >( record );
                dead = vtbl < exe_base() || vtbl >= exe_base() + 0x4000000;
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER )
        {
            return true;
        }
        return dead;
    }

    // 134 - algum elemento morto ainda registrado nos containers rastreados
    bool lane_any_dead()
    {
        for ( auto& c : lane_containers )
        {
            if ( c == nullptr || !readable_ptr( c ) ||
                 !readable_ptr( static_cast< uint8_t* >( c ) + 0x10 ) ) continue;
            void** elements_arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
            auto* count = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
            if ( elements_arr == nullptr || !readable_ptr( elements_arr ) ||
                 *count == 0 || *count > 0x10000 ) continue;
            __try
            {
                for ( uint64_t i = 0; i < *count; ++i )
                    if ( lane_element_dead( elements_arr[ i ] ) ) return true;
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }
        return false;
    }

    struct loose_pos_t { float x, z; const void* t; };

    // posicao das carretas soltas lida do corpo fisico - so leitura de
    // ponteiros, seguro no meio da tempestade de religacao
    int lane_loose_positions( loose_pos_t* out, const int cap )
    {
        int n = 0;
        const auto add = [&]( const void* t )
        {
            if ( t == nullptr || n >= cap || !is_trailer_obj( t ) ) return;
            float p4[ 4 ] = {}, v4[ 4 ] = {};
            if ( phys_probe( const_cast< void* >( t ), p4, v4, nullptr ) )
            {
                out[ n ].x = p4[ 0 ];
                out[ n ].z = p4[ 2 ];
                out[ n ].t = t;
                ++n;
            }
        };
        for ( const void* d : detached_trailers ) add( d );
        for ( const void* d : plugin_detached ) add( d );
        for ( uint32_t i = 0; i < max_trailers; ++i )
            if ( detached_idx[ i ] ) add( canon[ i ] );
        return n;
    }

    // elemento a menos de ~40m de uma carreta solta e o obstaculo dela -
    // na religacao o tipo dele morre por um instante e a poda arrancava
    // o obstaculo da carreta parada (a T0 atropelada)
    bool lane_el_near_loose( const void* el, const loose_pos_t* pos, const int n )
    {
        float ex = 0.f, ez = 0.f;
        __try
        {
            const float* f = reinterpret_cast< const float* >(
                static_cast< const uint8_t* >( el ) + 0x28 );
            ex = f[ 0 ];
            ez = f[ 1 ];
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return false; }
        for ( int i = 0; i < n; ++i )
        {
            const float dx = ex - pos[ i ].x;
            const float dz = ez - pos[ i ].z;
            if ( dx * dx + dz * dz < 1600.f ) return true;
        }
        return false;
    }

    int lane_ptr_canon( const void* p );

    // carreta solta na rua: lista de desatreladas, flag do plugin ou canon
    // sem junta e sem pai - carreta atrelada de volta nao conta
    bool lane_trailer_loose( const void* p )
    {
        if ( is_detached( p ) || is_plugin_detached( p ) ) return true;
        const int idx = lane_ptr_canon( p );
        if ( idx < 0 ) return false;
        void* t = canon[ idx ];
        if ( detached_idx[ idx ] ) return true;
        bool loose = false;
        __try
        {
            loose = joint( t ) == nullptr &&
                    prism::offsets::field< void* >( t, 0x1080 ) == nullptr;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return loose;
    }

    // elemento nosso: qualquer campo dele (ou do registro, do dono ou do host)
    // aponta para uma carreta solta - so comparacao de ponteiros,
    // nenhuma funcao do jogo e chamada durante a tempestade
    bool lane_el_is_ours( const void* el )
    {
        const auto scan_obj = []( const void* obj ) -> bool
        {
            if ( obj == nullptr || !readable_ptr( obj ) ) return false;
            const void* const* f = static_cast< const void* const* >( obj );
            for ( int k = 0; k < 0x60; ++k )
                if ( lane_trailer_loose( f[ k ] ) ) return true;
            return false;
        };
        __try
        {
            if ( scan_obj( el ) ) return true;
            const auto* e = static_cast< const uint8_t* >( el );
            void* rec = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x80 );
            void* own = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x88 );
            void* host = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0xF0 );
            if ( rec != el && scan_obj( rec ) ) return true;
            if ( own != el && own != rec && scan_obj( own ) ) return true;
            if ( host != el && host != rec && host != own && scan_obj( host ) ) return true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return false;
    }

    // o elemento referencia uma carreta atrelada (canon com junta)
    bool lane_el_joined_ref( const void* el )
    {
        const auto scan_obj = []( const void* obj ) -> bool
        {
            if ( obj == nullptr || !readable_ptr( obj ) ) return false;
            const void* const* f = static_cast< const void* const* >( obj );
            for ( int k = 0; k < 0x60; ++k )
            {
                const int idx = lane_ptr_canon( f[ k ] );
                if ( idx >= 0 && joint( canon[ idx ] ) != nullptr ) return true;
            }
            return false;
        };
        __try
        {
            if ( scan_obj( el ) ) return true;
            const auto* e = static_cast< const uint8_t* >( el );
            void* rec = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x80 );
            void* own = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x88 );
            void* host = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0xF0 );
            if ( rec != el && scan_obj( rec ) ) return true;
            if ( own != el && own != rec && scan_obj( own ) ) return true;
            if ( host != el && host != rec && host != own && scan_obj( host ) ) return true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return false;
    }

    // conjunto todo atrelado: toda canon existente tem junta
    bool lane_all_jointed()
    {
        bool any = false;
        for ( uint32_t i = 0; i < max_trailers; ++i )
        {
            if ( canon[ i ] == nullptr ) continue;
            any = true;
            if ( joint( canon[ i ] ) == nullptr ) return false;
        }
        return any;
    }

    // selo de vida: guarda o tipo (vtbl) de cada elemento enquanto vivo;
    // quando a religacao carimba tipo morto o plugin regrava o selo -
    // uma escrita por morte, max 3 seguidas (depois para e registra)
    struct lane_vtbl_mem { void* el; uint64_t vt; int dead_streak; bool revived; };
    lane_vtbl_mem lane_vtbl_seen[ 128 ] = {};
    int lane_vtbl_seen_n = 0;

    lane_vtbl_mem* lane_vtbl_find( const void* el )
    {
        const int n = lane_vtbl_seen_n < 128 ? lane_vtbl_seen_n : 128;
        for ( int i = 0; i < n; ++i )
            if ( lane_vtbl_seen[ i ].el == el ) return &lane_vtbl_seen[ i ];
        return nullptr;
    }

    lane_vtbl_mem* lane_vtbl_remember( void* el, const uint64_t vt )
    {
        lane_vtbl_mem* m = lane_vtbl_find( el );
        if ( m == nullptr )
        {
            m = &lane_vtbl_seen[ lane_vtbl_seen_n % 128 ];
            ++lane_vtbl_seen_n;
            m->el = el;
            m->vt = 0;
            m->revived = false;
        }
        if ( m->vt != vt ) m->revived = false;
        m->vt = vt;
        m->dead_streak = 0;
        return m;
    }

    bool lane_el_revive( void* el )
    {
        lane_vtbl_mem* m = lane_vtbl_find( el );
        if ( m != nullptr ) ++m->dead_streak;
        if ( m == nullptr || m->vt == 0 || m->dead_streak > 3 ) return false;
        *reinterpret_cast< uint64_t* >( el ) = m->vt;
        m->revived = true;
        return true;
    }

    // selo vivo emprestado de um irmao: elemento saudavel cujo registro e
    // dono tem os mesmos tipos que os do morto - mesma classe de elemento
    uint64_t lane_el_vtbl_guess( const void* el )
    {
        uint64_t ervt = 0, eovt = 0;
        __try
        {
            const auto* e = static_cast< const uint8_t* >( el );
            void* rec = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x80 );
            void* own = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x88 );
            if ( rec != nullptr && readable_ptr( rec ) )
                ervt = *reinterpret_cast< const uint64_t* >( rec );
            if ( own != nullptr && readable_ptr( own ) )
                eovt = *reinterpret_cast< const uint64_t* >( own );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return 0; }
        if ( ervt == 0 && eovt == 0 ) return 0;
        for ( const auto& c : lane_containers )
        {
            if ( c == nullptr ) continue;
            __try
            {
                void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
                auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
                if ( arr == nullptr || cnt == nullptr ) continue;
                const uint64_t n = *cnt;
                for ( uint64_t i = 0; i < n && i < 0x10000; ++i )
                {
                    void* o = arr[ i ];
                    if ( o == nullptr || o == el ) continue;
                    const uint64_t vt = *reinterpret_cast< const uint64_t* >( o );
                    if ( vt < exe_base() || vt >= exe_base() + 0x4000000 ) continue;
                    const auto* ob = static_cast< const uint8_t* >( o );
                    void* rec = *reinterpret_cast< void** >( const_cast< uint8_t* >( ob ) + 0x80 );
                    void* own = *reinterpret_cast< void** >( const_cast< uint8_t* >( ob ) + 0x88 );
                    uint64_t rvt = 0, ovt = 0;
                    if ( rec != nullptr && readable_ptr( rec ) )
                        rvt = *reinterpret_cast< const uint64_t* >( rec );
                    if ( own != nullptr && readable_ptr( own ) )
                        ovt = *reinterpret_cast< const uint64_t* >( own );
                    if ( ( ervt == 0 || rvt == ervt ) && ( eovt == 0 || ovt == eovt ) )
                        return vt;
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }
        return 0;
    }

    // algum campo do elemento (ou do registro, dono ou host) resolve p/ a carreta
    bool lane_el_points_to( const void* el, const void* want )
    {
        const int widx = lane_ptr_canon( want );
        const auto holds = [ want, widx ]( const void* obj ) -> bool
        {
            if ( obj == nullptr || !readable_ptr( obj ) ) return false;
            const void* const* f = static_cast< const void* const* >( obj );
            for ( int k = 0; k < 0x60; ++k )
            {
                if ( f[ k ] == want ) return true;
                if ( widx >= 0 && lane_ptr_canon( f[ k ] ) == widx ) return true;
            }
            return false;
        };
        __try
        {
            if ( holds( el ) ) return true;
            const auto* e = static_cast< const uint8_t* >( el );
            void* rec = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x80 );
            void* own = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x88 );
            void* host = *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0xF0 );
            if ( rec != el && holds( rec ) ) return true;
            if ( own != el && own != rec && holds( own ) ) return true;
            if ( host != el && host != rec && host != own && holds( host ) ) return true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return false;
    }

    // a traseira do dono do elo cortado fica ~10m adiante na coordenada,
    // no sentido da carreta que era o alvo - tangente da pista medida nos
    // elementos vizinhos vivos, sem chamar nada do jogo
    void lane_el_set_rear( void* el, void** arr, const uint64_t n )
    {
        const claim_cut_t* cc = nullptr;
        {
            const int cuts = claim_cuts_n < 16 ? claim_cuts_n : 16;
            for ( int i = 0; i < cuts; ++i )
            {
                const claim_cut_t& c = claim_cuts[ i ];
                if ( c.el == el ) { cc = &c; break; }
            }
            if ( cc == nullptr )
            {
                for ( int i = 0; i < cuts; ++i )
                {
                    const claim_cut_t& c = claim_cuts[ i ];
                    if ( c.owner != nullptr && c.target != nullptr &&
                         lane_el_points_to( el, c.owner ) &&
                         lane_el_points_to( el, c.target ) )
                    {
                        cc = &c;
                        break;
                    }
                }
            }
            if ( cc == nullptr ) return;
        }
        float ecoord = 0.f, ex = 0.f, ez = 0.f;
        float ax = 0.f, az = 0.f, acoord = 0.f;
        float bx = 0.f, bz = 0.f, bcoord = 0.f;
        int pts = 0;
        __try
        {
            const auto* e = static_cast< const uint8_t* >( el );
            ecoord = *reinterpret_cast< const float* >( e + 0x90 );
            ex = *reinterpret_cast< const float* >( e + 0x28 );
            ez = *reinterpret_cast< const float* >( e + 0x2C );
            for ( uint64_t i = 0; i < n; ++i )
            {
                void* o = arr[ i ];
                if ( o == nullptr || o == el ) continue;
                const uint64_t vt = *reinterpret_cast< const uint64_t* >( o );
                if ( vt < exe_base() || vt >= exe_base() + 0x4000000 ) continue;
                const auto* ob = static_cast< const uint8_t* >( o );
                const float oc = *reinterpret_cast< const float* >( ob + 0x90 );
                if ( oc - ecoord > -9.5f && oc - ecoord < 9.5f )
                {
                    const float ox = *reinterpret_cast< const float* >( ob + 0x28 );
                    const float oz = *reinterpret_cast< const float* >( ob + 0x2C );
                    if ( pts == 0 || oc < acoord ) { acoord = oc; ax = ox; az = oz; }
                    if ( pts == 0 || oc > bcoord ) { bcoord = oc; bx = ox; bz = oz; }
                    ++pts;
                }
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return; }
        const float dcoord = bcoord - acoord;
        float rear = 0.f;
        float posdx = 0.f, posdz = 0.f;
        if ( pts >= 2 && dcoord >= 2.f )
        {
            const float s = ( cc->tx - cc->ox ) * ( bx - ax ) +
                            ( cc->tz - cc->oz ) * ( bz - az );
            if ( s == 0.f ) return;
            rear = s > 0.f ? bcoord + 3.f : acoord - 3.f;
            posdx = ( bx - ax ) / dcoord * ( rear - ecoord );
            posdz = ( bz - az ) / dcoord * ( rear - ecoord );
        }
        else
        {
            float tsum = 0.f;
            int tn = 0;
            for ( const auto& oc2 : lane_containers )
            {
                if ( oc2 == nullptr ) continue;
                __try
                {
                    void** a2 = *reinterpret_cast< void*** >( static_cast< uint8_t* >( oc2 ) + 8 );
                    auto* c2 = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( oc2 ) + 0x10 );
                    if ( a2 == nullptr || c2 == nullptr ) continue;
                    for ( uint64_t i = 0; i < *c2 && i < 0x10000; ++i )
                    {
                        void* o = a2[ i ];
                        if ( o == nullptr || o == el ) continue;
                        const uint64_t vt = *reinterpret_cast< const uint64_t* >( o );
                        if ( vt < exe_base() || vt >= exe_base() + 0x4000000 ) continue;
                        if ( lane_el_points_to( o, cc->target ) )
                        {
                            tsum += *reinterpret_cast< const float* >(
                                static_cast< uint8_t* >( o ) + 0x90 );
                            ++tn;
                        }
                    }
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }
            if ( tn == 0 ) return;
            rear = ecoord + ( tsum / tn > ecoord ? 9.f : -9.f );
            const float wx = cc->tx - cc->ox, wz = cc->tz - cc->oz;
            const float wl = sqrtf( wx * wx + wz * wz );
            if ( wl < 1.f ) return;
            posdx = wx / wl * 9.f;
            posdz = wz / wl * 9.f;
        }
        __try
        {
            auto* e = static_cast< uint8_t* >( el );
            *reinterpret_cast< float* >( e + 0x90 ) = rear;
            *reinterpret_cast< float* >( e + 0x28 ) = ex + posdx;
            *reinterpret_cast< float* >( e + 0x2C ) = ez + posdz;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return; }
        CCore::g_instance->info(
            "lane el na traseira: {:p} coord {:.1f} -> {:.1f}", el, ecoord, rear );
    }

    // clones do obstaculo: elemento morto real do mesmo container
    // ressuscitado e reposicionado - objeto completo, com todos os
    // ponteiros internos validos; vt guarda o selo morto para repor
    struct lane_fake_t
    {
        void* el = nullptr;
        uint64_t vt = 0;
        void* container = nullptr;
        void* owner = nullptr;
        float fx = 0.f, fz = 0.f;
        bool used = false;
    };
    lane_fake_t lane_fakes[ 16 ] = {};

    // o ponteiro e um elemento nosso reutilizado - a varredura ignora
    bool lane_el_is_fake( const void* el )
    {
        for ( auto& f : lane_fakes )
            if ( f.used && f.el == el ) return true;
        return false;
    }

    // qual carreta solta o elemento referencia - campos, registro, dono e
    // host; nulo quando nenhum campo aponta para carreta solta
    void* lane_el_loose_trailer( const void* el )
    {
        void* found = nullptr;
        const auto scan = [&found]( const void* obj )
        {
            if ( obj == nullptr || !readable_ptr( obj ) ) return;
            const void* const* f = static_cast< const void* const* >( obj );
            for ( int k = 0; k < 0x60 && found == nullptr; ++k )
                if ( lane_trailer_loose( f[ k ] ) )
                    found = const_cast< void* >( f[ k ] );
        };
        __try
        {
            scan( el );
            const auto* e = static_cast< const uint8_t* >( el );
            if ( found == nullptr ) scan( *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x80 ) );
            if ( found == nullptr ) scan( *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0x88 ) );
            if ( found == nullptr ) scan( *reinterpret_cast< void** >( const_cast< uint8_t* >( e ) + 0xF0 ) );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        if ( found == nullptr ) return nullptr;
        const int idx = lane_ptr_canon( found );
        return idx >= 0 ? canon[ idx ] : found;
    }

    void lane_make_fakes( void* el, void* owner, void* container,
                          const float dirx, const float dirz,
                          const float px, const float pz )
    {
        if ( el == nullptr || owner == nullptr || container == nullptr ) return;
        int have = 0;
        for ( auto& f : lane_fakes ) if ( f.used && f.owner == owner ) ++have;
        if ( have >= 2 ) return;
        float ecoord = 0.f, ex = 0.f, ez = 0.f;
        float ax = 0.f, az = 0.f, acoord = 0.f;
        float bx = 0.f, bz = 0.f, bcoord = 0.f;
        int pts = 0;
        void** arr = nullptr;
        uint64_t* cnt = nullptr;
        __try
        {
            const auto* e = static_cast< const uint8_t* >( el );
            ecoord = *reinterpret_cast< const float* >( e + 0x90 );
            ex = *reinterpret_cast< const float* >( e + 0x28 );
            ez = *reinterpret_cast< const float* >( e + 0x2C );
            arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( container ) + 8 );
            cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( container ) + 0x10 );
            if ( arr == nullptr || cnt == nullptr ) return;
            for ( uint64_t i = 0; i < *cnt && i < 0x10000; ++i )
            {
                void* o = arr[ i ];
                if ( o == nullptr || lane_el_is_fake( o ) ) continue;
                const uint64_t vt = *reinterpret_cast< const uint64_t* >( o );
                if ( vt < exe_base() || vt >= exe_base() + 0x4000000 ) continue;
                const auto* ob = static_cast< const uint8_t* >( o );
                const float oc = *reinterpret_cast< const float* >( ob + 0x90 );
                if ( oc - ecoord > -10.f && oc - ecoord < 10.f )
                {
                    const float ox2 = *reinterpret_cast< const float* >( ob + 0x28 );
                    const float oz2 = *reinterpret_cast< const float* >( ob + 0x2C );
                    if ( pts == 0 || oc < acoord ) { acoord = oc; ax = ox2; az = oz2; }
                    if ( pts == 0 || oc > bcoord ) { bcoord = oc; bx = ox2; bz = oz2; }
                    ++pts;
                }
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return; }
        const float half = pts >= 2 ? ( bcoord - acoord ) * 0.5f : 0.f;
        const float pad = half < 6.f ? 9.f - half : 3.f;
        const float wanted[ 2 ] = { ( pts >= 2 ? acoord : ecoord ) - pad,
                                    ( pts >= 2 ? bcoord : ecoord ) + pad };
        float tx = 0.f, tz = 0.f;
        const float dcoord = bcoord - acoord;
        if ( pts >= 2 && dcoord >= 2.f )
        {
            tx = ( bx - ax ) / dcoord;
            tz = ( bz - az ) / dcoord;
        }
        else
        {
            const float wl = sqrtf( dirx * dirx + dirz * dirz );
            if ( wl >= 1.f ) { tx = dirx / wl; tz = dirz / wl; }
        }
        for ( int w = 0; w < 2 && have < 2; ++w )
        {
            lane_fake_t* slot = nullptr;
            for ( auto& f : lane_fakes ) if ( !f.used ) { slot = &f; break; }
            if ( slot == nullptr ) return;
            __try
            {
                void* host = nullptr;
                for ( uint64_t i = 0; i < *cnt && i < 0x10000; ++i )
                {
                    void* o = arr[ i ];
                    if ( o == nullptr || o == el || lane_el_is_fake( o ) ) continue;
                    const uint64_t vt = *reinterpret_cast< const uint64_t* >( o );
                    if ( vt >= exe_base() && vt < exe_base() + 0x4000000 ) continue;
                    bool cut = false;
                    const int cuts = claim_cuts_n < 16 ? claim_cuts_n : 16;
                    for ( int ci = 0; ci < cuts; ++ci )
                        if ( claim_cuts[ ci ].el == o ) { cut = true; break; }
                    if ( cut ) continue;
                    host = o;
                    break;
                }
                if ( host == nullptr ) return;
                const uint64_t dead_vt =
                    *reinterpret_cast< const uint64_t* >( host );
                if ( !lane_el_revive( host ) )
                {
                    const uint64_t gvt = lane_el_vtbl_guess( host );
                    if ( gvt == 0 ) continue;
                    *reinterpret_cast< uint64_t* >( host ) = gvt;
                    lane_vtbl_remember( host, gvt );
                }
                const auto* e = static_cast< const uint8_t* >( el );
                auto* h = static_cast< uint8_t* >( host );
                *reinterpret_cast< void** >( h + 0x80 ) =
                    *reinterpret_cast< void* const* >( e + 0x80 );
                *reinterpret_cast< void** >( h + 0x88 ) =
                    *reinterpret_cast< void* const* >( e + 0x88 );
                *reinterpret_cast< float* >( h + 0x90 ) = wanted[ w ];
                *reinterpret_cast< float* >( h + 0x28 ) =
                    ex + tx * ( wanted[ w ] - ecoord );
                *reinterpret_cast< float* >( h + 0x2C ) =
                    ez + tz * ( wanted[ w ] - ecoord );
                slot->el = host;
                slot->vt = dead_vt;
                slot->container = container;
                slot->owner = owner;
                slot->fx = px;
                slot->fz = pz;
                slot->used = true;
                ++have;
                CCore::g_instance->info(
                    "lane obstaculo extra: {:p} coord {:.1f} no container {:p}",
                    host, wanted[ w ], container );
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) { return; }
        }
    }

    // 307 - carimba dono-falso nos elementos mortos dos containers rastreados:
    // leitores nativos sem gancho deixam de achar dono nulo. sem VirtualQuery -
    // a leitura protegida e mais barata que perguntar ao kernel todo frame
    void lane_sweep_containers()
    {
        loose_pos_t loose[ max_trailers * 3 ];
        const int nloose = lane_loose_positions( loose, max_trailers * 3 );
        const int ncuts = claim_cuts_n < 16 ? claim_cuts_n : 16;
        // o monitor só escreve depois de meio segundo do ultimo evento -
        // o jogo precisa desse tempo para rodar a religacao sozinho
        const bool may_write = static_cast< int32_t >(
            GetTickCount() - lane_write_after.load( std::memory_order_acquire ) ) >= 0;
        struct seed_t { void* el; void* t; void* c; };
        seed_t seeds[ 48 ];
        int nseeds = 0;
        for ( int ci = 0; ci < ncuts; ++ci ) claim_cuts[ ci ].in_list = false;
        for ( int cx = 0; cx < 128; ++cx )
        {
            void* c = lane_containers[ cx ];
            if ( c == nullptr ) continue;
            __try
            {
                void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
                auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
                if ( arr == nullptr || cnt == nullptr ) continue;
                uint64_t n = *cnt;
                if ( n == 0 || n > 0x10000 ) continue;
                if ( n > lane_cont_max[ cx ] ) lane_cont_max[ cx ] = n;
                for ( uint64_t k = 0; k < n; ++k )
                {
                    void* el = arr[ k ];
                    if ( el == nullptr || lane_el_is_fake( el ) ) continue;
                    for ( int ci = 0; ci < ncuts; ++ci )
                        if ( claim_cuts[ ci ].el == el )
                            claim_cuts[ ci ].in_list = true;
                    bool remove = false;
                    const char* why = "morto";
                    __try
                    {
                        const uint64_t vt = *reinterpret_cast< const uint64_t* >( el );
                        if ( vt < exe_base() || vt >= exe_base() + 0x4000000 )
                        {
                            bool ours = lane_el_is_ours( el ) ||
                                        lane_el_near_loose( el, loose, nloose );
                            if ( !ours )
                            {
                                for ( int ci = 0; ci < ncuts; ++ci )
                                {
                                    claim_cut_t& cc = claim_cuts[ ci ];
                                    if ( cc.el == el ) { ours = true; break; }
                                    if ( cc.el == nullptr && cc.owner != nullptr &&
                                         lane_el_points_to( el, cc.owner ) &&
                                         lane_el_points_to( el, cc.target ) )
                                    {
                                        cc.el = el;
                                        cc.container = c;
                                        ours = true;
                                        break;
                                    }
                                }
                            }
                            if ( ours && may_write )
                            {
                                bool ok = lane_el_revive( el );
                                if ( !ok )
                                {
                                    const uint64_t gvt = lane_el_vtbl_guess( el );
                                    if ( gvt != 0 )
                                    {
                                        *reinterpret_cast< uint64_t* >( el ) = gvt;
                                        lane_vtbl_mem* m = lane_vtbl_remember( el, gvt );
                                        m->revived = true;
                                        ok = true;
                                    }
                                }
                                if ( ok )
                                {
                                    lane_el_set_rear( el, arr, n );
                                    CCore::g_instance->info(
                                        "lane el ressuscitado: {:p} no container {:p}", el, c );
                                }
                                else
                                {
                                    static int prot_logged = 0;
                                    if ( prot_logged++ < 8 )
                                        CCore::g_instance->info(
                                            "lane el protegido: {:p} no container {:p}", el, c );
                                }
                            }
                            else if ( !ours )
                            {
                                const uint64_t rvt = *reinterpret_cast< const uint64_t* >(
                                    static_cast< uint8_t* >( el ) + 0x80 );
                                if ( rvt >= exe_base() && rvt < exe_base() + 0x4000000 )
                                {
                                    remove = true;
                                    why = "fantasma";
                                }
                            }
                        }
                        else
                        {
                            for ( int ci = 0; ci < ncuts; ++ci )
                            {
                                claim_cut_t& cc = claim_cuts[ ci ];
                                if ( cc.el == nullptr && cc.owner != nullptr &&
                                     lane_el_points_to( el, cc.owner ) &&
                                     lane_el_points_to( el, cc.target ) )
                                {
                                    cc.el = el;
                                    cc.container = c;
                                    break;
                                }
                            }
                            lane_vtbl_mem* m = lane_vtbl_remember( el, vt );
                            if ( may_write && nseeds < 48 )
                            {
                                void* t = lane_el_loose_trailer( el );
                                if ( t != nullptr )
                                    seeds[ nseeds++ ] = { el, t, c };
                            }
                            if ( m->revived && !lane_el_is_ours( el ) &&
                                 ( lane_el_joined_ref( el ) || lane_all_jointed() ) )
                            {
                                m->revived = false;
                                remove = true;
                                why = "engatado";
                            }
                            else if ( may_write && *reinterpret_cast< void** >(
                                    static_cast< uint8_t* >( el ) + 0x88 ) != lane_dead_owner &&
                                lane_element_dead( el ) )
                            {
                                *reinterpret_cast< void** >( static_cast< uint8_t* >( el ) + 0x88 ) =
                                    lane_dead_owner;
                                CCore::g_instance->info(
                                    "lane morto carimbado: el {:p} no container {:p}", el, c );
                            }
                        }
                    }
                    __except ( EXCEPTION_EXECUTE_HANDLER ) { remove = may_write; }
                    if ( remove && may_write )
                    {
                        for ( int ci = 0; ci < ncuts; ++ci )
                            if ( claim_cuts[ ci ].el == el )
                                claim_cuts[ ci ].el = nullptr;
                        std::memmove( arr + k, arr + k + 1, ( n - k - 1 ) * sizeof( void* ) );
                        arr[ n - 1 ] = nullptr;
                        *cnt = --n;
                        --k;
                        CCore::g_instance->info(
                            "lane {} removido: el {:p} do container {:p}", why, el, c );
                    }
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) { c = nullptr; }
        }
        if ( !may_write ) return;
        for ( int ci = 0; ci < ncuts; ++ci )
        {
            claim_cut_t& cc = claim_cuts[ ci ];
            if ( cc.el == nullptr ) continue;
            if ( !lane_trailer_loose( cc.owner ) )
            {
                void* doomed[ 3 ] = { cc.el, nullptr, nullptr };
                int doomed_n = 1;
                for ( auto& f : lane_fakes )
                    if ( f.used && f.owner == cc.owner )
                    {
                        __try
                        {
                            if ( readable_ptr( f.el ) )
                                *reinterpret_cast< uint64_t* >( f.el ) = f.vt;
                        }
                        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                        f.used = false;
                        f.el = nullptr;
                    }
                for ( int d = 0; d < doomed_n; ++d )
                {
                    __try
                    {
                        void* c = cc.container;
                        if ( c == nullptr || !readable_ptr( c ) ) continue;
                        void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
                        auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
                        if ( arr == nullptr || cnt == nullptr ) continue;
                        for ( uint64_t k = 0; k < *cnt && k < 0x10000; ++k )
                        {
                            if ( arr[ k ] == doomed[ d ] )
                            {
                                std::memmove( arr + k, arr + k + 1,
                                              ( *cnt - k - 1 ) * sizeof( void* ) );
                                arr[ *cnt - 1 ] = nullptr;
                                *cnt -= 1;
                                CCore::g_instance->info(
                                    "lane obstaculo liberado: el {:p} do container {:p}",
                                    doomed[ d ], c );
                                break;
                            }
                        }
                    }
                    __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                }
                cc.el = nullptr;
                continue;
            }
            if ( cc.in_list ) continue;
            bool ok = false;
            __try
            {
                void* c = cc.container;
                if ( c != nullptr && readable_ptr( c ) && readable_ptr( cc.el ) )
                {
                    const float ex = *reinterpret_cast< const float* >(
                        static_cast< uint8_t* >( cc.el ) + 0x28 );
                    const float ec = *reinterpret_cast< const float* >(
                        static_cast< uint8_t* >( cc.el ) + 0x90 );
                    void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
                    auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
                    uint64_t max = 0;
                    for ( int cx = 0; cx < 128; ++cx )
                        if ( lane_containers[ cx ] == c ) { max = lane_cont_max[ cx ]; break; }
                    if ( arr != nullptr && cnt != nullptr && *cnt < max &&
                         *cnt < 0x10000 && ex == ex && ec == ec && ex > -1e6f && ex < 1e6f )
                    {
                        arr[ *cnt ] = cc.el;
                        *cnt += 1;
                        const uint64_t vt = *reinterpret_cast< const uint64_t* >( cc.el );
                        if ( vt < exe_base() || vt >= exe_base() + 0x4000000 )
                        {
                            uint64_t gvt = lane_el_vtbl_guess( cc.el );
                            if ( gvt != 0 )
                                *reinterpret_cast< uint64_t* >( cc.el ) = gvt;
                        }
                        lane_vtbl_mem* m = lane_vtbl_remember( cc.el, *reinterpret_cast< const uint64_t* >( cc.el ) );
                        m->revived = true;
                        lane_el_set_rear( cc.el, arr, *cnt );
                        ok = true;
                        CCore::g_instance->info(
                            "lane obstaculo recolocado: el {:p} no container {:p}", cc.el, c );
                    }
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) { ok = false; }
            if ( !ok && !cc.lost_logged )
            {
                cc.lost_logged = true;
                CCore::g_instance->info(
                    "lane obstaculo fora da lista: el {:p} elo {:p}->{:p}",
                    cc.el, cc.owner, cc.target );
            }
        }
        // clone so nasce quando a carreta perdeu o obstaculo: nenhum
        // elemento vivo referencia ela - cobre frente e traseira pelo
        // vizinho vivo mais perto
        for ( int i = 0; i < nloose; ++i )
        {
            bool covered = false;
            for ( int s = 0; s < nseeds && !covered; ++s )
                if ( seeds[ s ].t == loose[ i ].t ) covered = true;
            for ( int ci = 0; ci < ncuts && !covered; ++ci )
                if ( claim_cuts[ ci ].in_list && claim_cuts[ ci ].owner == loose[ i ].t )
                    covered = true;
            if ( covered ) continue;
            void* best = nullptr;
            void* bc = nullptr;
            float bd = 144.f;
            for ( int cx = 0; cx < 128; ++cx )
            {
                void* c = lane_containers[ cx ];
                if ( c == nullptr || !readable_ptr( c ) ) continue;
                __try
                {
                    void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
                    auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
                    if ( arr == nullptr || cnt == nullptr ) continue;
                    for ( uint64_t k = 0; k < *cnt && k < 0x10000; ++k )
                    {
                        void* o = arr[ k ];
                        if ( o == nullptr || lane_el_is_fake( o ) ) continue;
                        const uint64_t vt = *reinterpret_cast< const uint64_t* >( o );
                        if ( vt < exe_base() || vt >= exe_base() + 0x4000000 ) continue;
                        const auto* ob = static_cast< const uint8_t* >( o );
                        const float dx = *reinterpret_cast< const float* >( ob + 0x28 ) - loose[ i ].x;
                        const float dz = *reinterpret_cast< const float* >( ob + 0x2C ) - loose[ i ].z;
                        const float d2 = dx * dx + dz * dz;
                        if ( d2 < bd ) { bd = d2; best = o; bc = c; }
                    }
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }
            if ( best != nullptr )
                lane_make_fakes( best, const_cast< void* >( loose[ i ].t ), bc,
                                 0.f, 0.f, loose[ i ].x, loose[ i ].z );
        }
        // clone sai da pista quando a carreta dona atrela ou nao ha mais
        // carreta solta perto dele
        for ( auto& f : lane_fakes )
        {
            if ( !f.used ) continue;
            bool gone;
            if ( f.owner != nullptr )
            {
                gone = !lane_trailer_loose( f.owner );
            }
            else
            {
                gone = true;
                for ( int i = 0; i < nloose; ++i )
                {
                    const float dx = f.fx - loose[ i ].x, dz = f.fz - loose[ i ].z;
                    if ( dx * dx + dz * dz < 2025.f ) { gone = false; break; }
                }
            }
            if ( !gone ) continue;
            __try
            {
                if ( readable_ptr( f.el ) )
                {
                    *reinterpret_cast< uint64_t* >( f.el ) = f.vt;
                    CCore::g_instance->info(
                        "lane obstaculo liberado: clone {:p} do container {:p}",
                        f.el, f.container );
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            f.used = false;
            f.el = nullptr;
        }
    }

    // 292 - censo dos elementos de lane-obstacle: total, donos únicos, ligados a canon
    void lane_census( int& elements, int& owners, int& ours )
    {
        elements = owners = ours = 0;
        void* seen[ 64 ] = {};
        // F2: agrupa as posicoes (+0x28 x, +0x2C z) numa grade de 10 unidades -
        // centenas de elementos no mesmo ponto = um unico objeto registrado
        // centenas de vezes
        struct poscluster { int x, z; uint32_t n; };
        static poscluster clusters[ 24 ] = {};
        for ( auto& c : clusters ) c = { 0, 0, 0 };
        for ( auto& c : lane_containers )
        {
            if ( c == nullptr || !readable_ptr( c ) ||
                 !readable_ptr( static_cast< uint8_t* >( c ) + 0x10 ) ) continue;
            void** elements_arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
            auto* count = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
            if ( elements_arr == nullptr || !readable_ptr( elements_arr ) ||
                 *count == 0 || *count > 0x10000 ) continue;
            __try
            {
                for ( uint64_t i = 0; i < *count; ++i )
                {
                    void* el = elements_arr[ i ];
                    if ( el == nullptr || !readable_ptr( el ) ) continue;
                    ++elements;
                    __try
                    {
                        const float ex = *reinterpret_cast< const float* >(
                            static_cast< uint8_t* >( el ) + 0x28 );
                        const float ez = *reinterpret_cast< const float* >(
                            static_cast< uint8_t* >( el ) + 0x2C );
                        const int gx = static_cast< int >( ex / 10.0f );
                        const int gz = static_cast< int >( ez / 10.0f );
                        for ( auto& c : clusters )
                        {
                            if ( c.n == 0 ) { c.x = gx; c.z = gz; c.n = 1; break; }
                            if ( c.x == gx && c.z == gz ) { ++c.n; break; }
                        }
                    }
                    __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                    static int el_dumps = 0;
                    if ( el_dumps < 3 )
                    {
                        ++el_dumps;
                        uint64_t q[ 18 ] = {};
                        __try
                        {
                            memcpy( q, el, sizeof( q ) );
                        }
                        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                        CCore::g_instance->info(
                            "lane el[{}] {:p}: {:016x} {:016x} {:016x} {:016x} {:016x} {:016x}"
                            " {:016x} {:016x} {:016x} {:016x} {:016x} {:016x}"
                            " {:016x} {:016x} {:016x} {:016x} {:016x} {:016x}",
                            el_dumps, el, q[ 0 ], q[ 1 ], q[ 2 ], q[ 3 ], q[ 4 ], q[ 5 ],
                            q[ 6 ], q[ 7 ], q[ 8 ], q[ 9 ], q[ 10 ], q[ 11 ],
                            q[ 12 ], q[ 13 ], q[ 14 ], q[ 15 ], q[ 16 ], q[ 17 ] );
                    }
                    void* own = *reinterpret_cast< void** >( static_cast< uint8_t* >( el ) + 0x88 );
                    if ( own == nullptr ) continue;
                    bool dup = false;
                    for ( auto* s : seen ) { if ( s == nullptr ) break; if ( s == own ) { dup = true; break; } }
                    if ( !dup )
                    {
                        for ( auto& s : seen ) { if ( s == nullptr ) { s = own; break; } }
                        ++owners;
                    }
                    if ( is_trailer_obj( own ) )
                    {
                        if ( canon_index_of( own ) >= 0 ) ++ours;
                    }
                    else
                    {
                        // o dono e sub-objeto de veiculo: mapeia varrendo os
                        // campos da carreta (direcao trailer->dono), com cache
                        static void* map_own[ 64 ] = {};
                        static int map_ci[ 64 ] = {};
                        int ci = -1;
                        for ( int m = 0; m < 64 && map_own[ m ] != nullptr; ++m )
                        {
                            if ( map_own[ m ] == own ) { ci = map_ci[ m ]; break; }
                        }
                        if ( ci < 0 )
                        {
                            for ( uint32_t k = 0; k < max_trailers && canon[ k ] != nullptr && ci < 0; ++k )
                            {
                                __try
                                {
                                    void** f = reinterpret_cast< void** >( canon[ k ] );
                                    for ( int b = 0; b < 0x2800 / 8; ++b )
                                    {
                                        if ( f[ b ] == own ) { ci = static_cast< int >( k ); break; }
                                    }
                                }
                                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                            }
                            for ( int m = 0; m < 64; ++m )
                            {
                                if ( map_own[ m ] == nullptr )
                                {
                                    map_own[ m ] = own;
                                    map_ci[ m ] = ci;
                                    break;
                                }
                            }
                            if ( ci >= 0 )
                                CCore::g_instance->info(
                                    "lane owner {:p} pertence a canon{} (campo da carreta)", own, ci );
                        }
                        if ( ci >= 0 ) ++ours;
                    }
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }
        static int cl_logs = 0;
        if ( cl_logs++ < 8 )
        {
            poscluster top[ 3 ] = {};
            for ( const auto& c : clusters )
            {
                if ( c.n == 0 ) continue;
                for ( int t = 0; t < 3; ++t )
                {
                    if ( c.n > top[ t ].n )
                    {
                        for ( int u = 2; u > t; --u ) top[ u ] = top[ u - 1 ];
                        top[ t ] = c;
                        break;
                    }
                }
            }
            if ( top[ 0 ].n > 1 )
                CCore::g_instance->info(
                    "lane clusters: {} @({}, {}) | {} @({}, {}) | {} @({}, {}) | total {}",
                    top[ 0 ].n, top[ 0 ].x * 10, top[ 0 ].z * 10,
                    top[ 1 ].n, top[ 1 ].x * 10, top[ 1 ].z * 10,
                    top[ 2 ].n, top[ 2 ].x * 10, top[ 2 ].z * 10, elements );
        }
    }

    // 293 - o ponteiro referencia uma carreta canon (corpo ou sub-objetos)
    int lane_ptr_canon( const void* p )
    {
        if ( p == nullptr ) return -1;
        for ( uint32_t k = 0; k < max_trailers && canon[ k ] != nullptr; ++k )
        {
            const auto* t = static_cast< const uint8_t* >( canon[ k ] );
            if ( p >= t && p < t + 0x2800 ) return static_cast< int >( k );
            __try
            {
                if ( p == prism::offsets::field< void* >( canon[ k ], 0x150 ) ||
                     p == prism::offsets::field< void* >( canon[ k ], 0xA0 ) ||
                     p == prism::offsets::field< void* >( canon[ k ], 0x1158 ) )
                {
                    return static_cast< int >( k );
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }
        return -1;
    }

    // 288 - despeja refs e tipos dos elementos de lane p/ identificar o que sao
    void lane_dump_refs( void* trl )
    {
        loose_pos_t loose[ max_trailers * 3 ];
        const int nloose = lane_loose_positions( loose, max_trailers * 3 );
        for ( int li = 0; li < nloose; ++li )
        {
            CCore::g_instance->info( "lane dump: carreta solta {} em ({:.1f},{:.1f})",
                                     li, loose[ li ].x, loose[ li ].z );
        }
        int idx = 0, shown = 0;
        uint64_t ovt[ 16 ] = {};
        int ovt_n[ 16 ] = {};
        for ( auto& c : lane_containers )
        {
            if ( c == nullptr || !readable_ptr( c ) ||
                 !readable_ptr( static_cast< uint8_t* >( c ) + 0x10 ) ) continue;
            void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( c ) + 8 );
            auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( c ) + 0x10 );
            if ( arr == nullptr || !readable_ptr( arr ) || *cnt == 0 || *cnt > 0x10000 ) continue;
            __try
            {
                for ( uint64_t i = 0; i < *cnt && idx < 240; ++i, ++idx )
                {
                    void* el = arr[ i ];
                    if ( el == nullptr || !readable_ptr( el ) ) continue;
                    void* rec = *reinterpret_cast< void** >( static_cast< uint8_t* >( el ) + 0x80 );
                    void* own = *reinterpret_cast< void** >( static_cast< uint8_t* >( el ) + 0x88 );
                    uint64_t recvt = 0, ownvt = 0;
                    __try
                    {
                        if ( rec != nullptr && readable_ptr( rec ) )
                            recvt = *reinterpret_cast< const uint64_t* >( rec );
                        if ( own != nullptr && readable_ptr( own ) )
                            ownvt = *reinterpret_cast< const uint64_t* >( own );
                    }
                    __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                    if ( ownvt != 0 )
                    {
                        bool known = false;
                        for ( int v = 0; v < 16; ++v )
                        {
                            if ( ovt[ v ] == ownvt ) { ++ovt_n[ v ]; known = true; break; }
                            if ( ovt[ v ] == 0 ) { ovt[ v ] = ownvt; ovt_n[ v ] = 1; known = true; break; }
                        }
                        ( void )known;
                    }
                    if ( shown < 12 )
                    {
                        ++shown;
                        float ex = 0.f, ez = 0.f, ecoord = 0.f;
                        __try
                        {
                            const float* f = reinterpret_cast< const float* >(
                                static_cast< uint8_t* >( el ) + 0x28 );
                            ex = f[ 0 ];
                            ez = f[ 1 ];
                            ecoord = *reinterpret_cast< const float* >(
                                static_cast< uint8_t* >( el ) + 0x90 );
                        }
                        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                        CCore::g_instance->info(
                            "lane el {:p} rec_vtbl=+0x{:X} own={:p} own_vtbl=+0x{:X} pos=({:.1f},{:.1f}) coord={:.1f} ours={}",
                            el,
                            recvt >= exe_base() && recvt < exe_base() + 0x4000000
                                ? recvt - exe_base() : recvt,
                            own,
                            ownvt >= exe_base() && ownvt < exe_base() + 0x4000000
                                ? ownvt - exe_base() : ownvt,
                            ex, ez, ecoord, lane_el_is_ours( el ) ? 1 : 0 );
                    }
                    auto scan = [ & ]( void* obj, const char* tag )
                    {
                        if ( obj == nullptr || !readable_ptr( obj ) ) return;
                        void** f = static_cast< void** >( obj );
                        for ( int k = 0; k < 96; ++k )
                        {
                            const int ci = lane_ptr_canon( f[ k ] );
                            if ( ci >= 0 )
                            {
                                CCore::g_instance->info(
                                    "lane el {:p} {}+0x{:X} -> canon{} (+0x{:X})", el, tag,
                                    k * 8, ci,
                                    static_cast< const uint8_t* >( f[ k ] ) -
                                        static_cast< const uint8_t* >( canon[ ci ] ) );
                            }
                        }
                    };
                    __try { scan( el, "el" ); } __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                    __try { scan( rec, "rec" ); } __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                    __try { scan( own, "own" ); } __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }
        for ( int v = 0; v < 16 && ovt[ v ] != 0; ++v )
        {
            CCore::g_instance->info( "lane own vtbl +0x{:X}: {} elemento(s)",
                                     ovt[ v ] - exe_base(), ovt_n[ v ] );
        }
        CCore::g_instance->info( "lane dump: {} elementos varridos p/ trailer {:p}", idx, trl );
    }

    // 294 - registra o container {+8 array,+0x10 count} achado num handle de consulta
    void lane_track_container( void* c )
    {
        if ( c == nullptr ) return;
        for ( auto& e : lane_containers ) { if ( e == c ) return; }
        if ( !readable_ptr( c ) ||
             !readable_ptr( static_cast< uint8_t* >( c ) + 0x10 ) ) return;
        for ( auto& e : lane_containers )
        {
            if ( e == c ) return;
            if ( e == nullptr ) { e = c; return; }
        }
    }

    // 295 - registra o nó {+0x20 array,+0x28 count} lido pela varredura
    void lane_track_node( void* n )
    {
        if ( n == nullptr ) return;
        for ( auto& e : lane_nodes ) { if ( e == n ) return; }
        if ( !readable_ptr( n ) ||
             !readable_ptr( static_cast< uint8_t* >( n ) + 0x28 ) ) return;
        for ( auto& e : lane_nodes )
        {
            if ( e == n ) return;
            if ( e == nullptr ) { e = n; break; }
        }
        __try
        {
            lane_track_container( *reinterpret_cast< void** >( static_cast< uint8_t* >( n ) + 0x18 ) );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
    }

    // 296 - registra o nó e o container dele para a poda
    void lane_register_node( void* node )
    {
        lane_node_cache_t* free_slot = nullptr;
        for ( auto& e : lane_known_nodes )
        {
            if ( e.node == node ) return;
            if ( e.node == nullptr && free_slot == nullptr ) free_slot = &e;
        }
        if ( free_slot == nullptr || node == nullptr ||
             !plausible_vfunc( node, 0xD0 / 8 ) ) return;
        free_slot->node = node;
        for ( auto& nd : lane_nodes )
        {
            if ( nd == node ) break;
            if ( nd == nullptr ) { nd = node; break; }
        }
        void* container = nullptr;
        __try
        {
            container = vcall< void* __fastcall( void* ) >( node, 0xD0 / 8 );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return; }
        if ( container == nullptr || !readable_ptr( container ) ||
             !readable_ptr( static_cast< uint8_t* >( container ) + 0x10 ) ) return;
        free_slot->container = container;
        for ( auto& c : lane_containers )
        {
            if ( c == container ) return;
            if ( c == nullptr ) { c = container; return; }
        }
    }

    // 297 - zera o tracking de lane — ponteiros ficam mortos após save-load
    void lane_tracking_reset()
    {
        for ( auto& c : lane_containers ) c = nullptr;
        for ( auto& m : lane_cont_max ) m = 0;
        for ( auto& f : lane_fakes ) { f.used = false; f.el = nullptr; }
        for ( auto& nd : lane_nodes ) nd = nullptr;
        for ( auto& e : lane_known_nodes ) { e.node = nullptr; e.container = nullptr; }
        lane_prune_frames = 0;
        lane_prune_idle = 0;
    }

    using lane_obstacle_insert_fn = uint8_t __fastcall( void* /*node*/, void* /*link*/, float /*pos*/ );
    // 135 - hook: sanitiza o container antes do insert nativo (o wipe por
    // vfunc5 foi removido: zerar a lista dispara re-registro total do jogo =
    // tempestade apaga/re-registra - a populacao viva e custo do jogo, nao nosso)
    uint8_t __fastcall hk_lane_obstacle_insert( void* node, void* link, float pos )
    {
        if ( !lane_guard_on.load( std::memory_order_acquire ) )
        {
            return lane_obstacle_insert_hook->get_original< lane_obstacle_insert_fn >()( node, link, pos );
        }
        const uint64_t tall0 = __rdtsc();
        ++lane_insert_calls;
        lane_register_node( node );
        static uint32_t ins_seq = 0;
        const uint32_t seq = ++ins_seq;
        if ( lane_prune_frames > 0 || ( seq & 0xF ) == 0 )
        {
            __try { lane_sanitize_node( node ); }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }
        if ( ( seq & 0x1F ) == 0 && link != nullptr && plausible_vfunc( link, 1 ) )
        {
            using type_fn = uint32_t __fastcall( void* );
            const auto gt = reinterpret_cast< type_fn* >( ( *reinterpret_cast< void** const* >( link ) )[ 1 ] );
            const uint32_t lt = gt( link );
            for ( auto& b : ins_type_bins )
            {
                if ( b.count == 0 || b.type == lt ) { b.type = lt; ++b.count; break; }
            }
        }
        if ( link != nullptr )
        {
            bool bad_link = true;
            __try
            {
                const auto lv = *reinterpret_cast< const uint64_t* >( link );
                bad_link = lv < exe_base() || lv >= exe_base() + 0x4000000;
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) { bad_link = true; }
            if ( bad_link ) return 0;
        }
        if ( link != nullptr &&
             GetTickCount64() < phys_log_until.load( std::memory_order_acquire ) )
        {
            bool seen = false;
            int slot = -1;
            for ( int i = 0; i < 64; ++i )
            {
                if ( ins_links_seen[ i ] == link ) { seen = true; break; }
                if ( ins_links_seen[ i ] == nullptr && slot < 0 ) slot = i;
            }
            if ( !seen && slot >= 0 )
            {
                ins_links_seen[ slot ] = link;
                uint32_t lt = 0;
                __try
                {
                    if ( plausible_vfunc( link, 1 ) )
                    {
                        using type_fn = uint32_t __fastcall( void* );
                        lt = reinterpret_cast< type_fn* >(
                            ( *reinterpret_cast< void** const* >( link ) )[ 1 ] )( link );
                    }
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                int ref = -1, refoff = 0;
                __try
                {
                    void** f = static_cast< void** >( link );
                    for ( int k = 0; k < 64 && ref < 0; ++k )
                    {
                        ref = lane_ptr_canon( f[ k ] );
                        if ( ref >= 0 ) refoff = k * 8;
                    }
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                if ( ref >= 0 )
                {
                    CCore::g_instance->info(
                        "ins link {:p} tipo=0x{:X} ref canon{} em +0x{:X}", link, lt, ref, refoff );
                }
                else
                {
                    CCore::g_instance->info( "ins link {:p} tipo=0x{:X} sem ref", link, lt );
                }
            }
        }
        const uint64_t tsc0 = __rdtsc();
        const auto r = lane_obstacle_insert_hook->get_original< lane_obstacle_insert_fn >()( node, link, pos );
        ins_tsc += __rdtsc() - tsc0;
        ins_all_tsc += __rdtsc() - tall0;
        return r;
    }

    using lane_obstacle_resolve_fn = void* __fastcall( void* /*handle*/ );
    // 298 - hook: elemento morto vira o elemento-fantasma, e o container entra na poda
    void* __fastcall hk_lane_obstacle_resolve( void* handle )
    {
        if ( !lane_guard_on.load( std::memory_order_acquire ) )
        {
            return lane_obstacle_resolve_hook->get_original< lane_obstacle_resolve_fn >()( handle );
        }
        void* el = nullptr;
        __try
        {
            lane_track_container( *reinterpret_cast< void** >(
                static_cast< uint8_t* >( handle ) + 8 ) );
            el = lane_obstacle_resolve_hook->get_original< lane_obstacle_resolve_fn >()( handle );
            if ( lane_element_dead( el ) ) return lane_fake_element;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER )
        {
            return lane_fake_element;
        }
        return el;
    }

    using lane_obstacle_scan_fn = void* __fastcall( void* /*node*/, uint32_t /*flags*/, float /*lo*/, float /*hi*/, float* /*out*/ );
    // 299 - carimba dono-falso nos elementos mortos e arranca do vetor do nó
    // os aposentados com registro embutido vivo (obstáculo fantasma)
    void lane_sanitize_node( void* node )
    {
        lane_track_node( node );
        void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( node ) + 0x20 );
        auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( node ) + 0x28 );
        const uint64_t n = ( arr != nullptr && cnt != nullptr ) ? *cnt : 0;
        if ( arr == nullptr || n == 0 || n >= 0x10000 ) return;
        loose_pos_t loose[ max_trailers * 3 ];
        const int nloose = lane_loose_positions( loose, max_trailers * 3 );
        for ( uint64_t k = 0; k < n; ++k )
        {
            void* el = arr[ k ];
            if ( el == nullptr || !readable_ptr( el ) ) continue;
            const uint64_t vt = *reinterpret_cast< const uint64_t* >( el );
            if ( vt < exe_base() || vt >= exe_base() + 0x4000000 )
            {
                __try
                {
                    const uint64_t rvt = *reinterpret_cast< const uint64_t* >(
                        static_cast< uint8_t* >( el ) + 0x80 );
                    if ( rvt >= exe_base() && rvt < exe_base() + 0x4000000 &&
                         !lane_el_is_ours( el ) &&
                         !lane_el_near_loose( el, loose, nloose ) )
                    {
                        std::memmove( arr + k, arr + k + 1, ( n - k - 1 ) * sizeof( void* ) );
                        arr[ n - 1 ] = nullptr;
                        *cnt = n - 1;
                        *reinterpret_cast< uint64_t* >(
                            static_cast< uint8_t* >( node ) + 0x74 ) |= 9;
                        CCore::g_instance->info(
                            "lane fantasma removido: el {:p} do no {:p}", el, node );
                        return;
                    }
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                continue;
            }
            if ( !lane_element_dead( el ) ) continue;
            *reinterpret_cast< void** >( static_cast< uint8_t* >( el ) + 0x88 ) =
                lane_dead_owner;
        }
    }

    // 300 - hook: arranca elementos mortos da lista do nó antes da varredura nativa
    void* __fastcall hk_lane_obstacle_scan( void* node, uint32_t flags, float lo, float hi, float* out )
    {
        if ( !lane_guard_on.load( std::memory_order_acquire ) )
        {
            return lane_obstacle_scan_hook->get_original< lane_obstacle_scan_fn >()( node, flags, lo, hi, out );
        }
        __try { lane_sanitize_node( node ); }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return lane_obstacle_scan_hook->get_original< lane_obstacle_scan_fn >()( node, flags, lo, hi, out );
    }

    // 301 - hook: a consulta do obstáculo mais próximo lia dono sem checar nulo
    void* __fastcall hk_lane_obstacle_query( void* node, uint32_t flags, float lo, float hi, float* out )
    {
        if ( !lane_guard_on.load( std::memory_order_acquire ) )
        {
            return lane_obstacle_query_hook->get_original< lane_obstacle_scan_fn >()( node, flags, lo, hi, out );
        }
        __try { lane_sanitize_node( node ); }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return lane_obstacle_query_hook->get_original< lane_obstacle_scan_fn >()( node, flags, lo, hi, out );
    }

    using lane_obstacle_sort_fn = uint8_t __fastcall( void* /*node*/, void* /*query*/, float /*pos*/ );
    // 281 - hook: o reordenador lê owner+0x10 de cada elemento — falha vira
    // "sem obstáculo" e arma a janela de poda
    uint8_t __fastcall hk_lane_obstacle_sort( void* node, void* query, float pos )
    {
        if ( !lane_guard_on.load( std::memory_order_acquire ) )
        {
            return lane_obstacle_sort_hook->get_original< lane_obstacle_sort_fn >()( node, query, pos );
        }
        __try
        {
            return lane_obstacle_sort_hook->get_original< lane_obstacle_sort_fn >()( node, query, pos );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER )
        {
            lane_prune_frames = 1;
            return 0;
        }
    }

    using sec_occupants_fn = void __fastcall( void* /*out*/, void* /*a2*/, void* /*subject*/,
        void* /*holder*/, void* /*a5*/, void* /*a6*/ );

    // 302 - arranca os elementos mortos de um registro de tipos (mesma poda da lane)
    void sec_registry_prune( void* reg )
    {
        if ( !readable_ptr( reg ) ||
             !readable_ptr( static_cast< uint8_t* >( reg ) + 0x18 ) ) return;
        void** arr = *reinterpret_cast< void*** >( static_cast< uint8_t* >( reg ) + 8 );
        auto* cnt = reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( reg ) + 0x10 );
        uint64_t n = ( arr != nullptr && cnt != nullptr ) ? *cnt : 0;
        if ( arr == nullptr || n == 0 || n > 0x10000 ) return;
        if ( !readable_ptr( arr ) ||
             !readable_ptr( reinterpret_cast< uint8_t* >( arr ) + n * 8 - 1 ) )
        {
            *cnt = 0;
            CCore::g_instance->info( "sec reg {:p}: vetor ilegivel - esvaziado", reg );
            return;
        }
        loose_pos_t loose[ max_trailers * 3 ];
        const int nloose = lane_loose_positions( loose, max_trailers * 3 );
        for ( uint64_t i = 0; i < n; ++i )
        {
            void* el = arr[ i ];
            bool dead = el == nullptr;
            if ( !dead )
            {
                __try
                {
                    const auto* vt = *reinterpret_cast< const uint64_t* const* >( el );
                    const uint64_t fn = vt != nullptr
                        ? *reinterpret_cast< const uint64_t* >(
                            reinterpret_cast< const uint8_t* >( vt ) + 0x60 ) : 0;
                    dead = reinterpret_cast< uint64_t >( vt ) < exe_base() ||
                        reinterpret_cast< uint64_t >( vt ) >= exe_base() + 0x4000000 ||
                        fn < exe_base() || fn >= exe_base() + 0x2000000;
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) { dead = true; }
            }
            if ( !dead || lane_el_is_ours( el ) ||
                 lane_el_near_loose( el, loose, nloose ) ) continue;
            CCore::g_instance->info( "sec reg {:p}: elemento morto {:p} removido (slot {})", reg, el, i );
            std::memmove( arr + i, arr + i + 1, ( n - i - 1 ) * sizeof( void* ) );
            arr[ n - 1 ] = nullptr;
            *cnt = --n;
            --i;
        }
    }

    // 303 - replica a resolução de tipos da rebuild e poda os dois registros dela
    void sec_occupants_prune( void* subject, void* holder )
    {
        if ( !readable_ptr( subject ) || !readable_ptr( holder ) ||
             !readable_ptr( static_cast< uint8_t* >( subject ) + 0xD2 ) ||
             !readable_ptr( static_cast< uint8_t* >( holder ) + 0x18 ) ) return;
        void* sec = prism::offsets::field< void* >( holder, 0x10 );
        if ( !readable_ptr( sec ) ||
             !readable_ptr( static_cast< uint8_t* >( sec ) + 0x144 ) ) return;
        const uint32_t ka = prism::offsets::field< uint16_t >( subject, 0xD0 );
        const uint32_t kb = prism::offsets::field< uint16_t >( sec, 0x142 );
        const uint32_t pair = ( ( kb != 0xFFFF ? kb : 0xFFFFu ) << 16 ) |
            ( ka != 0xFFFF ? ka : 0xFFFFu );
        if ( prism::offsets::field< uint32_t >( sec, 0x11C ) == pair ) return;
        void* ra = ka != 0xFFFF && sec_kind_resolve != nullptr
            ? sec_kind_resolve( ka ) : sec_reg_default;
        void* rb = kb != 0xFFFF && sec_kind_resolve != nullptr
            ? sec_kind_resolve( kb ) : sec_reg_default;
        static DWORD last_log = 0;
        if ( GetTickCount() - last_log >= 1000 )
        {
            last_log = GetTickCount();
            const auto cnt_of = []( void* r ) -> uint64_t
            {
                uint64_t n = 0;
                __try { n = *reinterpret_cast< uint64_t* >( static_cast< uint8_t* >( r ) + 0x10 ); }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                return n;
            };
            CCore::g_instance->info(
                "sec rebuild dirty: subj={:p} ka=0x{:X} sec={:p} kb=0x{:X} regA={:p} nA={} regB={:p} nB={}",
                subject, ka, sec, kb, ra, cnt_of( ra ), rb, cnt_of( rb ) );
        }
        sec_registry_prune( ra );
        if ( rb != ra ) sec_registry_prune( rb );
    }

    // 306 - hook: a rebuild de ocupantes iterava elemento morto do registro de tipos
    // (poda só vive 2s após atrelar/desatrelar e roda no máx. 1x a cada 100ms)
    void __fastcall hk_sec_occupants( void* out, void* a2, void* subject, void* holder,
                                      void* a5, void* a6 )
    {
        hk_timer hk_t{ HK_SEC };
        const DWORD now = GetTickCount();
        static std::atomic< DWORD > next_prune{ 0 };
        if ( static_cast< int32_t >( now - sec_prune_until.load( std::memory_order_acquire ) ) < 0 &&
             static_cast< int32_t >( now - next_prune.load( std::memory_order_acquire ) ) >= 0 )
        {
            next_prune.store( now + 100, std::memory_order_release );
            [&]()
            {
                __try { sec_occupants_prune( subject, holder ); }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }();
        }
        sec_occupants_hook->get_original< sec_occupants_fn >()( out, a2, subject, holder, a5, a6 );
    }

    // 136 - estaciona uma carreta solta (apoio + freio + registro)
    void native_park_detached( void* t )
    {
        if ( t == nullptr || !is_trailer_obj( t ) ) return;
        __try
        {
            if ( prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) != nullptr )
            {
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked ) = 1;
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) = 1;
            }
            if ( plausible_vfunc( t, 0x328 / 8 ) )
            {
                vcall< prism::physics_trailer_u_set_trailer_brace_fn >( t, 0x328 / 8, true );
            }
            prism::offsets::field< float >( t, prism::offsets::trailer_brake ) = 1.f;
            prism::offsets::field< float >( t, prism::offsets::trailer_service_brake ) = 0.f;
            prism::offsets::field< uint8_t >( t, prism::offsets::trailer_brake_forced ) = 1;
            if ( brace_anim_fn != nullptr )
            {
                prism::offsets::field< float >( t, 0x1240 ) = 1.f;
                brace_anim_fn( t, 1, 1.f / 3.f );
            }
            if ( notify_decoupled_fn != nullptr ) { ++notify_calls; notify_decoupled_fn( t ); }
            ++park_calls;
            traffic_detach_tail();
            lane_prune_frames = 1;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER )
        {
            CCore::g_instance->warning( "native park sequence faulted on {:p} (função 136)", t );
        }
    }

    // 304 - resolve RIP para o modulo dono do codigo (nome + offset interno)
    const char* crash_module_of( uint64_t rip, uint64_t& out_off )
    {
        static char name[ 64 ] = {};
        MEMORY_BASIC_INFORMATION mbi = {};
        if ( VirtualQuery( reinterpret_cast< const void* >( rip ), &mbi, sizeof( mbi ) ) == 0 ||
             mbi.AllocationBase == nullptr )
        {
            return nullptr;
        }
        char path[ MAX_PATH ] = {};
        if ( GetModuleFileNameA( static_cast< HMODULE >( mbi.AllocationBase ), path, MAX_PATH ) == 0 )
            return nullptr;
        const char* base = path;
        for ( const char* p = path; *p; ++p ) if ( *p == '\\' || *p == '/' ) base = p + 1;
        const size_t n = strlen( base ) < sizeof( name ) - 1 ? strlen( base ) : sizeof( name ) - 1;
        memcpy( name, base, n ); name[ n ] = 0;
        out_off = rip - reinterpret_cast< uint64_t >( mbi.AllocationBase );
        return name;
    }

    // 305 - abre o arquivo de crash uma vez e devolve o handle reutilizado
    //       pelo gravador à prova de falhas
    HANDLE crash_file_handle()
    {
        static HANDLE h = []() -> HANDLE
        {
            const char* profile = getenv( "USERPROFILE" );
            std::string path = std::string( profile != nullptr ? profile : "." ) +
                "\\Documents\\Euro Truck Simulator 2\\br_carretas_crash.txt";
            HANDLE fh = CreateFileA( path.c_str(), FILE_APPEND_DATA,
                FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS,
                FILE_ATTRIBUTE_NORMAL, nullptr );
            if ( fh != INVALID_HANDLE_VALUE && GetFileSize( fh, nullptr ) == 0 )
            {
                const char* hdr = "=== br_carretas crash dump ===\n";
                DWORD wr = 0;
                WriteFile( fh, hdr, static_cast< DWORD >( strlen( hdr ) ), &wr, nullptr );
            }
            return fh;
        }();
        return h;
    }

    struct crash_buf_t
    {
        char p[ 16384 ];
        int n = 0;
        void str( const char* s ) { while ( *s && n < static_cast< int >( sizeof( p ) ) - 2 ) p[ n++ ] = *s++; }
        void digits( uint64_t v )
        {
            char t[ 18 ];
            int i = 17;
            t[ i ] = 0;
            do { t[ --i ] = "0123456789ABCDEF"[ v & 0xF ]; v >>= 4; } while ( v );
            str( t + i );
        }
        void hex( uint64_t v ) { str( "0x" ); digits( v ); }
        void dec( uint64_t v )
        {
            char t[ 20 ];
            int i = 19;
            t[ i ] = 0;
            do { t[ --i ] = static_cast< char >( '0' + v % 10 ); v /= 10; } while ( v );
            str( t + i );
        }
        void flush( HANDLE h )
        {
            DWORD wr = 0;
            WriteFile( h, p, static_cast< DWORD >( n ), &wr, nullptr );
            n = 0;
        }
    };

    // 236 - gravador de crash à prova de falhas: WriteFile puro, sem heap nem CRT;
    //       um registro por falha única (rip+code), com registradores, objeto e pilha
    void crash_dump_write( EXCEPTION_POINTERS* ep )
    {
        static crash_buf_t b = {};
        const HANDLE h = crash_file_handle();
        if ( h == INVALID_HANDLE_VALUE ) return;
        const uint64_t rip = ep->ContextRecord != nullptr ? ep->ContextRecord->Rip : 0;
        const uint64_t exe_base = reinterpret_cast< uint64_t >( GetModuleHandle( nullptr ) );
        static uint64_t exe_end = 0;
        static uint64_t dll_base = 0, dll_end = 0;
        if ( exe_end == 0 )
        {
            const auto* dos = reinterpret_cast< const IMAGE_DOS_HEADER* >( exe_base );
            const auto* nt = reinterpret_cast< const IMAGE_NT_HEADERS64* >( exe_base + dos->e_lfanew );
            exe_end = exe_base + nt->OptionalHeader.SizeOfImage;
            MEMORY_BASIC_INFORMATION mb = {};
            if ( VirtualQuery( reinterpret_cast< const void* >( &crash_dump_write ), &mb, sizeof( mb ) ) != 0 )
            {
                dll_base = reinterpret_cast< uint64_t >( mb.AllocationBase );
                MEMORY_BASIC_INFORMATION m2 = {};
                uint64_t a = dll_base;
                while ( VirtualQuery( reinterpret_cast< const void* >( a ), &m2, sizeof( m2 ) ) != 0 &&
                        m2.AllocationBase == mb.AllocationBase ) a += m2.RegionSize;
                dll_end = a;
            }
        }
        b.str( "\n=== falha " ); b.hex( ep->ExceptionRecord->ExceptionCode );
        b.str( " rip=" ); b.hex( rip );
        uint64_t moff = 0;
        if ( const char* mod = crash_module_of( rip, moff ) )
        {
            b.str( " (" ); b.str( mod ); b.str( "+0x" ); b.digits( moff ); b.str( ")" );
        }
        b.str( " tick=" ); b.dec( GetTickCount64() );
        if ( const auto* fe = fn_index_lookup( rip ) )
        {
            b.str( " fn" ); b.dec( fe->num ); b.str( " " ); b.str( fe->name );
        }
        if ( ep->ExceptionRecord->NumberParameters > 1 )
        {
            b.str( "\n  acesso=" );
            b.str( ep->ExceptionRecord->ExceptionInformation[ 0 ] == 0 ? "leitura" :
                   ep->ExceptionRecord->ExceptionInformation[ 0 ] == 1 ? "escrita" : "execucao" );
            b.str( " endereco=" ); b.hex( ep->ExceptionRecord->ExceptionInformation[ 1 ] );
        }
        if ( ep->ContextRecord != nullptr )
        {
            const CONTEXT* c = ep->ContextRecord;
            const uint64_t regs[] = { c->Rax, c->Rbx, c->Rcx, c->Rdx, c->Rsi, c->Rdi,
                                      c->Rbp, c->Rsp, c->R8, c->R9, c->R10, c->R11,
                                      c->R12, c->R13, c->R14, c->R15 };
            const char* rn[] = { "rax", "rbx", "rcx", "rdx", "rsi", "rdi",
                                 "rbp", "rsp", "r8", "r9", "r10", "r11",
                                 "r12", "r13", "r14", "r15" };
            b.str( "\n  regs:" );
            for ( int i = 0; i < 16; ++i )
            {
                b.str( " " ); b.str( rn[ i ] ); b.str( "=" ); b.hex( regs[ i ] );
            }
            void* objs[ 4 ] = { reinterpret_cast< void* >( c->Rcx ),
                                reinterpret_cast< void* >( c->Rbx ),
                                reinterpret_cast< void* >( c->Rdi ),
                                reinterpret_cast< void* >( c->R11 ) };
            const char* on[] = { "rcx", "rbx", "rdi", "r11" };
            for ( int o = 0; o < 4; ++o )
            {
                void* node = objs[ o ];
                bool dup = false;
                for ( int d = 0; d < o; ++d ) if ( objs[ d ] == node ) dup = true;
                if ( dup ) continue;
                __try
                {
                    if ( !readable_ptr( node ) ) continue;
                    b.str( "\n  " ); b.str( on[ o ] ); b.str( " dump:" );
                    const uint64_t* q = static_cast< const uint64_t* >( node );
                    for ( int k = 0; k < 16; ++k )
                    {
                        b.str( " +0x" ); b.digits( k * 8 );
                        b.str( "=" ); b.hex( q[ k ] );
                    }
                }
                __except ( EXCEPTION_EXECUTE_HANDLER ) {}
            }
            __try
            {
                b.str( "\n  pilha:" );
                const auto* sp = reinterpret_cast< const uint64_t* >( c->Rsp );
                int n = 0;
                for ( int k = 0; k < 128 && n < 24; ++k )
                {
                    const uint64_t v = sp[ k ];
                    if ( v >= exe_base && v < exe_end )
                    {
                        b.str( " [rsp+" ); b.dec( k * 8 ); b.str( "]=exe+0x" );
                        b.digits( v - exe_base );
                        ++n;
                    }
                    else if ( v >= dll_base && v < dll_end )
                    {
                        b.str( " [rsp+" ); b.dec( k * 8 ); b.str( "]=dll+0x" );
                        b.digits( v - dll_base );
                        ++n;
                    }
                }
            }
            __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        }
        b.str( "\n" );
        b.flush( h );
    }

    // 235 - tratador de exceções: loga código, RIP, registradores e a função numerada
    LONG WINAPI crash_tracer( EXCEPTION_POINTERS* ep )
    {
        if ( ep == nullptr || ep->ExceptionRecord == nullptr ) return EXCEPTION_CONTINUE_SEARCH;
        const auto code = ep->ExceptionRecord->ExceptionCode;
        if ( code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_STACK_OVERFLOW &&
             code != 0xE24C4A02 /* purecall */ )
        {
            return EXCEPTION_CONTINUE_SEARCH;
        }
        const auto rip = ep->ContextRecord != nullptr ? ep->ContextRecord->Rip : 0;
        const auto base = reinterpret_cast< uint64_t >( GetModuleHandle( nullptr ) );

        if ( code == EXCEPTION_ACCESS_VIOLATION && ep->ContextRecord != nullptr &&
             rip == validated_va( 0x141BEA1C5 ) &&
             ep->ExceptionRecord->NumberParameters > 0 &&
             ep->ExceptionRecord->ExceptionInformation[ 0 ] == 0 /* leitura */ )
        {
            static int nav_curve_emulated = 0;
            if ( nav_curve_emulated < 4 )
            {
                ++nav_curve_emulated;
                CCore::g_instance->warning(
                    "nav curve read emulated (OOB index) at exe+0x1BEA1C5" );
            }
            ep->ContextRecord->Xmm5.Low = 0;
            ep->ContextRecord->Xmm5.High = 0;
            ep->ContextRecord->Rip += 5;
            return EXCEPTION_CONTINUE_EXECUTION;
        }

        static volatile LONG crash_seen_n = 0;
        static uint64_t crash_seen_rip[ 24 ] = {};
        static DWORD crash_seen_code[ 24 ] = {};
        bool new_fault = true;
        for ( LONG i = 0; i < crash_seen_n && i < 24; ++i )
        {
            if ( crash_seen_rip[ i ] == rip && crash_seen_code[ i ] == code )
            {
                new_fault = false;
                break;
            }
        }
        if ( new_fault )
        {
            const LONG s = InterlockedIncrement( &crash_seen_n ) - 1;
            if ( s < 24 ) { crash_seen_rip[ s ] = rip; crash_seen_code[ s ] = code; }
            else new_fault = false;
        }
        if ( !new_fault ) return EXCEPTION_CONTINUE_SEARCH;

        crash_dump_write( ep );

        if ( const auto* fe = fn_index_lookup( rip ) )
        {
            CCore::g_instance->warning( "falha 0x{:X} na função {} ({}) +0x{:X}",
                code, fe->num, fe->name, rip - fe->addr );
        }
        else
        {
            uint64_t moff = 0;
            if ( const char* mod = crash_module_of( rip, moff ) )
                CCore::g_instance->warning( "falha 0x{:X} em {} +0x{:X} (rip=0x{:X})", code, mod, moff, rip );
            else
                CCore::g_instance->warning( "falha 0x{:X} fora do plugin em 0x{:X}", code, rip );
        }

        if ( !settings::g_settings.debug_logs ) return EXCEPTION_CONTINUE_SEARCH;
        CCore::g_instance->warning(
            "AV 0x{:X} at exe+0x{:X} rax={:p} rbx={:p} rcx={:p} rdx={:p} rsi={:p} rdi={:p} r8={:p} addr={:p}",
            code, rip >= base ? rip - base : rip,
            ep->ContextRecord ? reinterpret_cast< void* >( ep->ContextRecord->Rax ) : nullptr,
            ep->ContextRecord ? reinterpret_cast< void* >( ep->ContextRecord->Rbx ) : nullptr,
            ep->ContextRecord ? reinterpret_cast< void* >( ep->ContextRecord->Rcx ) : nullptr,
            ep->ContextRecord ? reinterpret_cast< void* >( ep->ContextRecord->Rdx ) : nullptr,
            ep->ContextRecord ? reinterpret_cast< void* >( ep->ContextRecord->Rsi ) : nullptr,
            ep->ContextRecord ? reinterpret_cast< void* >( ep->ContextRecord->Rdi ) : nullptr,
            ep->ContextRecord ? reinterpret_cast< void* >( ep->ContextRecord->R8 ) : nullptr,
            ep->ExceptionRecord->NumberParameters > 1
                ? reinterpret_cast< void* >( ep->ExceptionRecord->ExceptionInformation[ 1 ] ) : nullptr );

        static uint64_t stack_rips[ 8 ] = {};
        static int stack_dumps = 0;
        const auto* dos = reinterpret_cast< const IMAGE_DOS_HEADER* >( base );
        const auto* nt = reinterpret_cast< const IMAGE_NT_HEADERS64* >( base + dos->e_lfanew );
        const uint64_t image_end = base + nt->OptionalHeader.SizeOfImage;
        bool seen_rip = false;
        for ( int i = 0; i < stack_dumps; ++i ) if ( stack_rips[ i ] == rip ) seen_rip = true;
        if ( ep->ContextRecord != nullptr && !seen_rip && stack_dumps < 8 )
        {
            stack_rips[ stack_dumps++ ] = rip;
            const auto* sp = reinterpret_cast< const uint64_t* >( ep->ContextRecord->Rsp );
            std::string found;
            int n = 0;
            for ( int k = 0; k < 96 && n < 14; ++k )
            {
                if ( !readable_ptr( sp + k ) ) break;
                const uint64_t v = sp[ k ];
                if ( v >= base && v < image_end )
                {
                    found += fmt::format( " [rsp+0x{:X}]=exe+0x{:X}", k * 8, v - base );
                    ++n;
                }
                else if ( const auto* fe = fn_index_lookup( v ) )
                {
                    found += fmt::format( " [rsp+0x{:X}]=fn{} {}+0x{:X}", k * 8,
                        fe->num, fe->name, v - fe->addr );
                    ++n;
                }
            }
            CCore::g_instance->warning( "AV stack (RIP outside exe):{}", found );
        }
        if ( ep->ContextRecord != nullptr && rip >= base + 0x1248750 && rip < base + 0x1248900 )
        {
            const uint64_t regs[] = { ep->ContextRecord->Rbx, ep->ContextRecord->Rcx,
                                      ep->ContextRecord->Rdx, ep->ContextRecord->Rax,
                                      ep->ContextRecord->Rdi };
            void* dumped[ 5 ] = {};
            int dn = 0;
            for ( const uint64_t r : regs )
            {
                void* node = reinterpret_cast< void* >( r );
                bool done = false;
                for ( int k = 0; k < dn; ++k ) if ( dumped[ k ] == node ) done = true;
                if ( done || !readable_ptr( node ) ) continue;
                dumped[ dn++ ] = node;
                std::string chain;
                void* seen[ 40 ];
                int sn = 0;
                for ( void* cur = node; cur != nullptr && readable_ptr( cur ) && sn < 40; )
                {
                    void* naddr = static_cast< uint8_t* >( cur ) + 0x68;
                    if ( !readable_ptr( naddr ) )
                    {
                        chain += fmt::format( " {:p}->DEAD", cur );
                        break;
                    }
                    void* next = *static_cast< void** >( naddr );
                    chain += fmt::format( " {:p}->{:p}", cur, next );
                    bool dup = false;
                    for ( int k = 0; k < sn; ++k ) if ( seen[ k ] == cur ) { dup = true; break; }
                    if ( dup ) { chain += " LOOP"; break; }
                    seen[ sn++ ] = cur;
                    cur = next;
                }
                CCore::g_instance->warning( "phys chain {:p}:{}", node, chain );
            }
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
    // 137 - instala o rastreador de crashes (VEH)
    void install_crash_tracer()
    {
        static PVOID h = AddVectoredExceptionHandler( 1, crash_tracer );
        if ( h != nullptr )
        {
            crash_file_handle();
            CCore::g_instance->info( "crash tracer installed" );
        }
    }

    // 138 - vfunc fake que devolve nulo
    void* __fastcall purecall_null_vfunc( void* /*self*/ ) { return nullptr; }
    void* purecall_fake_vtbl[ 64 ] = {};
    struct purecall_fake_t { void* vtbl; uint8_t pad[ 248 ]; };
    purecall_fake_t purecall_fake = { purecall_fake_vtbl };

    // 139 - monta a vtable fake do purecall, arma o dono-fantasma e o elemento-fantasma
    void init_purecall_fake()
    {
        for ( auto& slot : purecall_fake_vtbl )
        {
            slot = reinterpret_cast< void* >( &purecall_null_vfunc );
        }
        *reinterpret_cast< void** >( lane_dead_owner ) = purecall_fake_vtbl;
        *reinterpret_cast< void** >( lane_fake_element + 0x88 ) = lane_dead_owner;
        *reinterpret_cast< float* >( lane_fake_element + 0x90 ) = 1.0e30f;
    }

    // 140 - hook: engole purecall do iterador de componentes
    void* __fastcall hk_purecall( void* /*object*/ )
    {
        const auto ret = reinterpret_cast< uint64_t >( _ReturnAddress() );
        const auto base = reinterpret_cast< uint64_t >( GetModuleHandle( nullptr ) );
        const auto rva = ret - base;
        static uint64_t seen[ 32 ] = {};
        for ( auto& s : seen )
        {
            if ( s == ret ) break;
            if ( s == 0 )
            {
                s = ret;
                CCore::g_instance->warning( "purecall swallowed at exe+0x{:X} (função 140)", rva );
                break;
            }
        }
        if ( rva >= 0x927C60 && rva < 0x927CBF ) return &purecall_fake;
        if ( rva >= 0x1291840 && rva < 0x1297840 ) return &purecall_fake;
        if ( rva >= 0x12B0000 && rva < 0x12C0000 ) return &purecall_fake;
        return nullptr;
    }

    // 141 - reexibe carretas escondidas
    void unhide_detached()
    {

        if ( cargo_freeze() || tp_cooldown > 0 || canon_age < 90 ||
             !canon_all_trailer_objs() ) return;
        for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            void* t = canon[ i ];
            if ( !is_trailer_obj( t ) || joint( t ) != nullptr ) continue;
            if ( !is_detached( t ) && !is_plugin_detached( t ) ) continue;
            if ( prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) != nullptr )
            {
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked ) = 1;
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) = 1;
                prism::offsets::field< float >( t, 0x123C ) = 0.f;
                prism::offsets::field< float >( t, 0x1240 ) = 0.f;
            }
            else if ( trailer_teleport_hook != nullptr )
            {
                hook_xform_t xf{};
                if ( hook_world( t, xf ) )
                {
                    using teleport_fn_t = void __fastcall( void*, void* );
                    teleport_safe( t, &xf );
                }
            }
        }
    }

    // 142 - trava de estacionamento emulada (âncora de pose)
    void update_parked_locks()
    {
        if ( tp_cooldown > 0 ) --tp_cooldown;
        if ( cargo_freeze() ) return;
        for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            if ( tp_cooldown > 0 )
            {
                anchor_valid[ i ] = false;
                anchor_settling[ i ] = false;
                anchor_delay[ i ] = 0;
                continue;
            }
            void* t = canon[ i ];

            if ( readable_span( t, 0x1200 ) < 0x1200 || joint( t ) != nullptr ||
                 ( !is_detached( t ) && !is_plugin_detached( t ) ) )
            {
                anchor_valid[ i ] = false;
                anchor_settling[ i ] = false;
                anchor_delay[ i ] = 0;
                continue;
            }

            void* mgr = readable_ptr( parked_record_mgr ) ? *parked_record_mgr : nullptr;

            if ( mgr == nullptr &&
                 prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) != nullptr )
            {
                prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) = nullptr;
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked ) = 0;
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) = 0;
                CCore::g_instance->info( "c{}: orphan parked record dropped (no manager)", i );
            }
            if ( record_retry[ i ] > 0 ) --record_retry[ i ];
            const bool wants_record = i == 0 &&
                prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) == nullptr &&
                ( is_detached( t ) || is_plugin_detached( t ) );
            if ( wants_record && mgr != nullptr ) record_mgr_logged[ i ] = false;
            if ( wants_record && mgr == nullptr && !record_mgr_logged[ i ] )
            {
                record_mgr_logged[ i ] = true;
                CCore::g_instance->info(
                    "parked record manager ainda não existe - c{} segue na âncora emulada", i );
            }
            if ( wants_record &&
                record_retry[ i ] == 0 &&
                parked_record_mgr != nullptr &&
                mgr != nullptr )
            {
                void* rec = nullptr;
                __try
                {
                    void** it = mgr != nullptr && readable_ptr(
                        reinterpret_cast< uint8_t* >( mgr ) + 0x748 )
                        ? prism::offsets::field< void** >( mgr, 0x740 ) : nullptr;
                    const uint64_t nrec = mgr != nullptr && readable_ptr(
                        reinterpret_cast< uint8_t* >( mgr ) + 0x748 )
                        ? prism::offsets::field< uint64_t >( mgr, 0x748 ) : 0;
                    if ( it != nullptr && nrec > 0 && nrec < 0x1000 )
                    {
                        for ( uint64_t k = 0; k < nrec; ++k )
                        {
                            void* e = it[ k ];
                            if ( e != nullptr && readable_ptr( e ) &&
                                prism::offsets::field< void* >( e, 0x178 ) == t )
                            {
                                rec = e;
                                break;
                            }
                        }
                    }
                }
                __except ( factory_fault_filter( i, GetExceptionInformation() ) )
                {
                }
                if ( rec != nullptr )
                {
                    prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) = rec;
                    prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked ) = 1;
                    prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) = 1;
                    record_tried[ i ] = true;
                    record_quiet[ i ] = 0;
                    CCore::g_instance->info( "existing parked record {:p} linked to c{}", rec, i );
                }
                else
                {

                    record_retry[ i ] = 20;
                    if ( record_quiet[ i ] < 5 )
                    {
                        ++record_quiet[ i ];
                        CCore::g_instance->warning(
                            "no existing T0 parked record for c{} - retrying", i );
                    }
                }
            }

            if ( i == 0 &&
                prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) != nullptr &&
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) != 0 &&
                parked_record_listed( t ) )
            {
                anchor_valid[ i ] = false;
                anchor_settling[ i ] = false;
                anchor_delay[ i ] = 0;
                continue;
            }

            if ( !anchor_valid[ i ] )
            {
                hook_xform_t xf{};
                if ( !hook_world( t, xf ) ) continue;
                ++anchor_delay[ i ];
                if ( anchor_delay[ i ] < 600 )
                {
                    const float hx = xf.pos.x - anchor_home[ i ].pos.x;
                    const float hy = xf.pos.y - anchor_home[ i ].pos.y;
                    const float hz = xf.pos.z - anchor_home[ i ].pos.z;
                    if ( hx * hx + hy * hy + hz * hz > 0.002f * 0.002f )
                    {
                        anchor_home[ i ] = xf;
                        anchor_settle[ i ] = 0;
                        continue;
                    }
                    if ( anchor_delay[ i ] < 7 || ++anchor_settle[ i ] < 3 ) continue;
                }
                anchor_valid[ i ] = true;
                anchor_xform[ i ] = xf;
                anchor_home[ i ] = xf;
                anchor_settle[ i ] = 0;
                anchor_age[ i ] = 0;
                anchor_settling[ i ] = true;
                anchor_fixes[ i ] = 0;
                continue;
            }
            hook_xform_t now{};
            if ( !hook_world( t, now ) || trailer_teleport_hook == nullptr ) continue;
            ++anchor_age[ i ];

            {
                void* slave =
                    readable_ptr( static_cast< uint8_t* >( t ) + prism::offsets::trailer_slave )
                        ? prism::offsets::field< void* >( t, prism::offsets::trailer_slave )
                        : nullptr;
                const bool slave_j = slave != nullptr && readable_ptr( slave ) &&
                    readable_ptr( static_cast< uint8_t* >( slave ) + prism::offsets::trailer_physics_joint ) &&
                    joint( slave ) != nullptr;
                if ( slave != anchor_prev_slave[ i ] ||
                     slave_j != anchor_prev_slave_j[ i ] )
                {
                    anchor_prev_slave[ i ] = slave;
                    anchor_prev_slave_j[ i ] = slave_j;
                    anchor_settle[ i ] = 0;
                    anchor_age[ i ] = 0;
                    anchor_settling[ i ] = true;
                }
            }
            const float mx = now.pos.x - anchor_xform[ i ].pos.x;
            const float my = now.pos.y - anchor_xform[ i ].pos.y;
            const float mz = now.pos.z - anchor_xform[ i ].pos.z;
            const quat_t& aq = anchor_xform[ i ].quat;
            const float qdot = aq.w * now.quat.w + aq.x * now.quat.x +
                               aq.y * now.quat.y + aq.z * now.quat.z;
            const float rotd = 1.f - std::fabs( qdot );
            const bool moving = mx * mx + my * my + mz * mz > 0.02f * 0.02f || rotd > 0.001f;
            if ( anchor_settle[ i ] < 5 && anchor_age[ i ] < 40 )
            {

                anchor_settling[ i ] = true;
                const float hx = now.pos.x - anchor_home[ i ].pos.x;
                const float hy = now.pos.y - anchor_home[ i ].pos.y;
                const float hz = now.pos.z - anchor_home[ i ].pos.z;

                if ( ( hx * hx + hz * hz > 1.5f * 1.5f || hy < -0.5f ) &&
                     trailer_teleport_hook != nullptr )
                {
                    using teleport_fn_t = void __fastcall( void* /*trailer*/, void* /*transform*/ );
                    teleport_safe( t, &anchor_home[ i ] );
                    anchor_xform[ i ] = anchor_home[ i ];
                    anchor_settle[ i ] = 0;
                    continue;
                }
                if ( moving )
                {
                    anchor_xform[ i ] = now;
                    anchor_settle[ i ] = 0;
                }
                else
                {
                    ++anchor_settle[ i ];
                }
                continue;
            }
            anchor_settling[ i ] = false;

            {
                const quat_t& q = anchor_xform[ i ].quat;
                const float up_y = 1.f - 2.f * ( q.x * q.x + q.z * q.z );
                if ( up_y < 0.85f )
                {
                    anchor_valid[ i ] = false;
                    anchor_settling[ i ] = true;
                    continue;
                }
            }

            if ( mx * mx + my * my + mz * mz > 0.08f * 0.08f || rotd > 0.004f )
            {

                using teleport_fn_t = void __fastcall( void* /*trailer*/, void* /*transform*/ );
                teleport_safe( t, &anchor_xform[ i ] );

                if ( ++anchor_fixes[ i ] >= 30 )
                {

                    CCore::g_instance->info(
                        "anchor: c{} fought the pose {}x (drift {:.3f}m) - recapturing",
                        i, anchor_fixes[ i ],
                        std::sqrt( mx * mx + my * my + mz * mz ) );
                    anchor_valid[ i ] = false;
                }
            }
        }
    }

    // 143 - desmarca "estacionada" nas carretas reengatadas
    void unpark_jointed( const bool* in_convoy )
    {
        for ( uint32_t i = 0; i < trailer_count; ++i )
        {
            if ( !in_convoy[ i ] ) continue;
            void* t = trailers[ i ];
            if ( joint( t ) == nullptr ) continue;
            const bool parked_flag = prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked ) != 0;
            const bool parked_rec = prism::offsets::field< void* >( t, prism::offsets::trailer_parked_state ) != nullptr;

            const bool parked_reg = prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) != 0;
            if ( !parked_flag && !parked_reg ) continue;

            prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked ) = 0;
            prism::offsets::field< uint8_t >( t, prism::offsets::trailer_parked_registered ) = 0;
            static void* unparked_t[ max_trailers ] = {};
            static void* unparked_j[ max_trailers ] = {};
            uint32_t slot = max_trailers, free_slot = max_trailers;
            for ( uint32_t s = 0; s < max_trailers; ++s )
            {
                if ( unparked_t[ s ] == t ) { slot = s; break; }
                if ( unparked_t[ s ] == nullptr && free_slot == max_trailers ) free_slot = s;
            }
            if ( slot == max_trailers )
            {
                if ( free_slot == max_trailers ) continue;
                slot = free_slot;
                unparked_t[ slot ] = t;
                unparked_j[ slot ] = nullptr;
            }
            if ( unparked_j[ slot ] == joint( t ) ) continue;
            unparked_j[ slot ] = joint( t );
            prism::offsets::field< float >( t, prism::offsets::trailer_brake ) = 0.f;
            prism::offsets::field< uint8_t >( t, prism::offsets::trailer_brake_forced ) = 0;

            if ( parked_rec ) parked_record_unlist( t );
            CCore::g_instance->info( "un-parked trailer {} (flag {} record {})", i, parked_flag, parked_rec );
        }
    }
    namespace
    {
        const bool fn_idx_reg = []()
        {
            fn_index_add( fn_addr_of( &render_cargo_restore_option ), 119, "render_cargo_restore_option" );
            fn_index_add( fn_addr_of( &snapshot_rig ), 120, "snapshot_rig" );
            fn_index_add( fn_addr_of( &hk_trailer_state_apply ), 121, "hk_trailer_state_apply" );
            fn_index_add( fn_addr_of( &hk_trailer_teleport ), 122, "hk_trailer_teleport" );
            fn_index_add( fn_addr_of( &settle_all_members ), 123, "settle_all_members" );
            fn_index_add( fn_addr_of( &hk_actor_teleport ), 124, "hk_actor_teleport" );
            fn_index_add( fn_addr_of( &find_trailer_actor ), 125, "find_trailer_actor" );
            fn_index_add( fn_addr_of( &sample_provider_vtbl ), 126, "sample_provider_vtbl" );
            fn_index_add( fn_addr_of( &find_trailer_provider ), 127, "find_trailer_provider" );
            fn_index_add( fn_addr_of( &cache_trailer_actor ), 128, "cache_trailer_actor" );
            fn_index_add( fn_addr_of( &factory_fault_filter ), 129, "factory_fault_filter" );
            fn_index_add( fn_addr_of( &dump_record_links ), 302, "dump_record_links" );
            fn_index_add( fn_addr_of( &memdump_write_obj ), 290, "memdump_write_obj" );
            fn_index_add( fn_addr_of( &memdump_world ), 303, "memdump_world" );
            fn_index_add( fn_addr_of( &dump_native_registry ), 130, "dump_native_registry" );
            fn_index_add( fn_addr_of( &parked_record_listed ), 131, "parked_record_listed" );
            fn_index_add( fn_addr_of( &parked_record_unlist ), 132, "parked_record_unlist" );
            fn_index_add( fn_addr_of( &lane_element_dead ), 133, "lane_element_dead" );
            fn_index_add( fn_addr_of( &lane_any_dead ), 134, "lane_any_dead" );
            fn_index_add( fn_addr_of( &lane_census ), 292, "lane_census" );
            fn_index_add( fn_addr_of( &lane_ptr_canon ), 293, "lane_ptr_canon" );
            fn_index_add( fn_addr_of( &lane_dump_refs ), 288, "lane_dump_refs" );
            fn_index_add( fn_addr_of( &lane_track_container ), 294, "lane_track_container" );
            fn_index_add( fn_addr_of( &lane_track_node ), 295, "lane_track_node" );
            fn_index_add( fn_addr_of( &lane_register_node ), 296, "lane_register_node" );
            fn_index_add( fn_addr_of( &lane_tracking_reset ), 297, "lane_tracking_reset" );
            fn_index_add( fn_addr_of( &hk_lane_obstacle_insert ), 135, "hk_lane_obstacle_insert" );
            fn_index_add( fn_addr_of( &hk_lane_obstacle_resolve ), 298, "hk_lane_obstacle_resolve" );
            fn_index_add( fn_addr_of( &lane_sweep_containers ), 307, "lane_sweep_containers" );
            fn_index_add( fn_addr_of( &lane_sanitize_node ), 299, "lane_sanitize_node" );
            fn_index_add( fn_addr_of( &hk_lane_obstacle_scan ), 300, "hk_lane_obstacle_scan" );
            fn_index_add( fn_addr_of( &hk_lane_obstacle_query ), 301, "hk_lane_obstacle_query" );
            fn_index_add( fn_addr_of( &hk_lane_obstacle_sort ), 281, "hk_lane_obstacle_sort" );
            fn_index_add( fn_addr_of( &sec_registry_prune ), 302, "sec_registry_prune" );
            fn_index_add( fn_addr_of( &sec_occupants_prune ), 303, "sec_occupants_prune" );
            fn_index_add( fn_addr_of( &hk_sec_occupants ), 306, "hk_sec_occupants" );
            fn_index_add( fn_addr_of( &native_park_detached ), 136, "native_park_detached" );
            fn_index_add( fn_addr_of( &crash_module_of ), 304, "crash_module_of" );
            fn_index_add( fn_addr_of( &crash_file_handle ), 305, "crash_file_handle" );
            fn_index_add( fn_addr_of( &crash_dump_write ), 236, "crash_dump_write" );
            fn_index_add( fn_addr_of( &crash_tracer ), 235, "crash_tracer" );
            fn_index_add( fn_addr_of( &install_crash_tracer ), 137, "install_crash_tracer" );
            fn_index_add( fn_addr_of( &purecall_null_vfunc ), 138, "purecall_null_vfunc" );
            fn_index_add( fn_addr_of( &init_purecall_fake ), 139, "init_purecall_fake" );
            fn_index_add( fn_addr_of( &hk_purecall ), 140, "hk_purecall" );
            fn_index_add( fn_addr_of( &unhide_detached ), 141, "unhide_detached" );
            fn_index_add( fn_addr_of( &update_parked_locks ), 142, "update_parked_locks" );
            fn_index_add( fn_addr_of( &unpark_jointed ), 143, "unpark_jointed" );
            return true;
        }();
    }
}
