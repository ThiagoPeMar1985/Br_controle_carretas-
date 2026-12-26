#include "trailer_shared.hpp"
#include "trailer_coupling_internal.hpp"

#include "scssdk_telemetry_event.h"
#include "common/scssdk_telemetry_common_configs.h"

#include "core.hpp"
#include "prism/offsets.hpp"
#include "settings/settings.hpp"

namespace br_carretas
{

    // 115 - chama o restore só se a opção "restaurar carga" estiver ligada
    void restore_parked_if_enabled()
    {
        if ( settings::g_settings.cargo_restore ) restore_parked();
    }

    // G3 atrasado: armado na entrega, passado quando tudo assentou
    static uint64_t cables_cmd_due_ms = 0;

    // fotografa a formacao atual por slot: pose, juncao, pai (cavalo ou slot
    // canon) e marcas - a materia-prima da restauracao por aresta
    bool snapshot_cargo_graph()
    {
        if ( cargo_slot_snapshot_count > 0 && in_cargo_window() ) return true;
        auto* game_actor = CCore::g_instance->get_game_actor();
        void* truck = game_actor != nullptr
            ? prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck ) : nullptr;

        uint32_t count = 0;
        while ( count < max_trailers && canon[ count ] != nullptr ) ++count;
        if ( count == 0 ) return false;

        for ( uint32_t i = 0; i < max_trailers; ++i ) cargo_slot_snapshot[ i ] = {};
        cargo_slot_snapshot_count = count;
        for ( uint32_t i = 0; i < count; ++i )
        {
            void* t = canon[ i ];
            cargo_slot_snap_t& slot = cargo_slot_snapshot[ i ];
            slot.valid = readable_ptr( t ) && hook_world( t, slot.xform );
            slot.jointed = readable_ptr( t ) && joint( t ) != nullptr;
            slot.detached_mark = is_detached( t );
            slot.plugin_detached_mark = is_plugin_detached( t );
            slot.detached_slot_mark = detached_idx[ i ];

            if ( !slot.jointed ) continue;
            void* parent = prism::offsets::field< void* >( t, prism::offsets::trailer_parent );
            if ( parent == truck && truck != nullptr )
            {
                slot.parent_is_truck = true;
            }
            else
            {
                slot.parent_slot = canon_index_of( parent );
                if ( slot.parent_slot < 0 )
                {
                    CCore::g_instance->warning(
                        "cargo snapshot incompleto: c{} pai {:p} fora dos slots canon",
                        i, parent );
                    slot.valid = false;
                }
            }
        }
        CCore::g_instance->info( "cargo snapshot: {} slots canon", count );
        return true;
    }

    // desfaz as juntas partidas antes da carga e devolve cada peca ao lugar
    // salvo; bloco unido entre si e desfeito, teleportado membro a membro e religado depois
    bool restore_cargo_detached()
    {
        if ( cargo_slot_snapshot_count == 0 ) return true;

        auto* game_actor = CCore::g_instance->get_game_actor();
        void* truck = game_actor != nullptr
            ? prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck ) : nullptr;

        const uint32_t count = cargo_slot_snapshot_count < max_trailers
            ? cargo_slot_snapshot_count : max_trailers;

        bool head[ max_trailers ] = {};
        bool member[ max_trailers ] = {};
        for ( uint32_t i = 1; i < count; ++i )
        {
            const cargo_slot_snap_t& saved = cargo_slot_snapshot[ i ];
            if ( !saved.valid ) continue;
            if ( !saved.jointed ) { head[ i ] = true; continue; }
            uint32_t cur = i;
            for ( uint32_t hops = 0; hops < max_trailers; ++hops )
            {
                const cargo_slot_snap_t& cs = cargo_slot_snapshot[ cur ];
                if ( cs.parent_is_truck ) break;
                if ( cs.parent_slot < 0 ||
                     static_cast< uint32_t >( cs.parent_slot ) >= count ) break;
                const cargo_slot_snap_t& ps = cargo_slot_snapshot[ cs.parent_slot ];
                if ( !ps.valid ) break;
                if ( !ps.jointed ) { member[ i ] = true; break; }
                cur = static_cast< uint32_t >( cs.parent_slot );
            }
        }

        for ( int i = static_cast< int >( count ) - 1; i >= 1; --i )
        {
            if ( !head[ i ] && !member[ i ] ) continue;
            void* t = canon[ i ];
            if ( t == nullptr || !readable_ptr( t ) || !is_trailer_obj( t ) ) return false;
            if ( joint( t ) == nullptr ) continue;
            void* parent = prism::offsets::field< void* >( t, prism::offsets::trailer_parent );
            if ( parent == nullptr || !readable_ptr( parent ) ) return false;
            disconnect_now( t, parent, parent == truck );
            if ( joint( t ) != nullptr )
            {
                CCore::g_instance->warning( "cargo edge restore could not detach c{}", i );
                return false;
            }
        }

        for ( uint32_t i = 1; i < count; ++i )
        {
            if ( !head[ i ] && !member[ i ] ) continue;
            hook_xform_t target = cargo_slot_snapshot[ i ].xform;
            if ( !teleport_safe( canon[ i ], &target ) ) return false;
        }

        bool connected[ max_trailers ] = {};
        for ( uint32_t pass = 0; pass < count; ++pass )
        {
            bool progress = false;
            for ( uint32_t i = 1; i < count; ++i )
            {
                if ( !member[ i ] || connected[ i ] ) continue;
                const cargo_slot_snap_t& saved = cargo_slot_snapshot[ i ];
                void* parent = canon[ saved.parent_slot ];
                if ( parent == nullptr || !readable_ptr( parent ) ) continue;
                void* t = canon[ i ];
                if ( joint( t ) != nullptr &&
                    prism::offsets::field< void* >( t, prism::offsets::trailer_parent ) == parent )
                {
                    connected[ i ] = true;
                    progress = true;
                    continue;
                }
                connect_now( t, parent, false );
                if ( joint( t ) != nullptr &&
                    prism::offsets::field< void* >( t, prism::offsets::trailer_parent ) == parent )
                {
                    connected[ i ] = true;
                    progress = true;
                    CCore::g_instance->info( "cargo edge restore: c{} religada na c{}", i, saved.parent_slot );
                }
            }
            if ( !progress ) break;
        }

        for ( uint32_t i = 1; i < count; ++i )
        {
            if ( !member[ i ] ) continue;
            void* t = canon[ i ];
            void* parent = canon[ cargo_slot_snapshot[ i ].parent_slot ];
            if ( joint( t ) == nullptr ||
                prism::offsets::field< void* >( t, prism::offsets::trailer_parent ) != parent )
            {
                CCore::g_instance->warning( "cargo edge restore could not relink c{}", i );
                return false;
            }
        }

        for ( uint32_t i = 1; i < count; ++i )
        {
            const cargo_slot_snap_t& saved = cargo_slot_snapshot[ i ];
            void* t = canon[ i ];
            if ( member[ i ] )
            {
                if ( saved.detached_mark ) mark_detached( t );
                else unmark_detached( t );
                if ( saved.plugin_detached_mark ) mark_plugin_detached( t );
                else unmark_plugin_detached( t );
                detached_idx[ i ] = saved.detached_slot_mark;
                anchor_valid[ i ] = false;
                continue;
            }
            if ( !head[ i ] ) continue;
            mark_detached( t );
            if ( saved.plugin_detached_mark ) mark_plugin_detached( t );
            detached_idx[ i ] = true;
            parked_xform[ i ] = saved.xform;
            parked_xform_valid[ i ] = true;
            anchor_valid[ i ] = false;
        }

        CCore::g_instance->info(
            "cargo edge restore complete: detached slots returned to saved poses" );
        return true;
    }

    // 116 - recoloca o conjunto após respawn de carga: re-detacha seções e teleporta pras poses salvas
    void restore_parked()
    {

        if ( cargo_freeze() ) return;
        bool entregue = false;
        if ( rig_armed )
        {
            rig_armed = false;

            bool any_detached = false;
            for ( int i = 0; i < max_trailers; ++i )
            {
                if ( detached_idx[ i ] ) { any_detached = true; break; }
            }
            const bool do_replay = rig_force_restore || any_detached;
            rig_force_restore = false;
            if ( do_replay && rig_truck_valid && actor_teleport_hook != nullptr )
            {
                if ( auto* game_actor = CCore::g_instance->get_game_actor() )
                {
                    using fn_t = void __fastcall( void*, void*, uint8_t, uint8_t );
                    actor_teleport_hook->get_original< fn_t >()(
                        game_actor, &rig_truck_xform, rig_replay_a3, rig_replay_a4 );
                }
            }
        }

        if ( cargo_slot_snapshot_count > 0 )
        {
            if ( restore_cargo_detached() )
            {
                cargo_slot_snapshot_count = 0;
                cables_cmd_due_ms = GetTickCount64() + 6000;
            }
            return;
        }

        for ( int i = static_cast< int >( max_trailers ) - 1; i >= 0; --i )
        {
            if ( !detached_idx[ i ] ) continue;

            if ( i > 0 && detached_idx[ i - 1 ] && canon[ i - 1 ] != nullptr && !own_head[ i ] ) continue;
            void* t = canon[ i ];
            if ( t == nullptr || !readable_ptr( t ) || joint( t ) == nullptr ) continue;

            void* parent = nullptr;
            bool parent_is_truck = false;
            if ( auto* game_actor = CCore::g_instance->get_game_actor() )
            {
                parent = ( i == 0 || t == truck_towed )
                    ? prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck )
                    : canon[ i - 1 ];
                parent_is_truck = ( i == 0 || t == truck_towed );
            }
            CCore::g_instance->info( "Restoring detached trailer {} after cargo respawn", i );

            if ( parent != nullptr && readable_ptr( parent )
                && ( parent_is_truck || is_trailer_obj( parent ) ) )
            {
                disconnect_now( t, parent, parent_is_truck );
                CCore::g_instance->info( "OK: desengate slot {} junta agora={:p}", i, joint( t ) );
            }
            else
            {
                CCore::g_instance->warning( "FALHOU: desengate slot {} - parent invalido", i );
            }

            for ( void* m = t; m != nullptr; )
            {

                if ( !readable_ptr( m ) || !is_trailer_obj( m ) ) break;
                const int mi = canon_index_of( m );
                if ( mi >= 0 && parked_xform_valid[ mi ] && trailer_teleport_hook != nullptr )
                {
                    hook_xform_t antes{};
                    hook_world( m, antes );
                    if ( teleport_safe( m, &parked_xform[ mi ] ) )
                    {
                        anchor_valid[ mi ] = false;
                        if ( carry_hold[ mi ] ) carry_park[ mi ] = 20;
                        carry_hold[ mi ] = false;
                        watch_frames[ mi ] = 300;
                        {
                            float p4[ 4 ] = {}, v4[ 4 ] = {};
                            watch_pin_valid[ mi ] = phys_probe( m, p4, v4, nullptr );
                            if ( watch_pin_valid[ mi ] )
                            {
                                watch_pin[ mi ][ 0 ] = parked_xform[ mi ].pos.x;
                                watch_pin[ mi ][ 1 ] = parked_xform[ mi ].pos.y;
                                watch_pin[ mi ][ 2 ] = parked_xform[ mi ].pos.z;
                                watch_pin[ mi ][ 3 ] = p4[ 3 ];
                                phys_pin( m, watch_pin[ mi ] );
                            }
                            else
                                CCore::g_instance->warning(
                                    "watch {}: corpo nao resolvido - sem pregamento", mi );
                        }
                        CCore::g_instance->info(
                            "OK: teleporte slot {} ({:.1f},{:.1f},{:.1f}) -> ({:.1f},{:.1f},{:.1f})",
                            mi, antes.pos.x, antes.pos.y, antes.pos.z,
                            parked_xform[ mi ].pos.x, parked_xform[ mi ].pos.y,
                            parked_xform[ mi ].pos.z );
                        entregue = true;
                    }
                    else
                    {
                        CCore::g_instance->warning( "FALHOU: teleporte slot {}", mi );
                        carry_hold[ mi ] = true;
                    }
                }
                void* next = prism::offsets::field< void* >( m, prism::offsets::trailer_slave );
                m = ( next != m && next != nullptr && readable_ptr( next )
                    && is_trailer_obj( next ) && joint( next ) != nullptr ) ? next : nullptr;
            }
        }

        if ( entregue )
        {
            cables_cmd_due_ms = GetTickCount64() + 6000;
        }
    }

    // 117 - desce o apoio da carreta pela vfunc nativa (protegido)
    void carry_set_brace( void* t )
    {
        __try
        {
            vcall< prism::physics_trailer_u_set_trailer_brace_fn >( t, prism::offsets::vfunc_set_brace, true );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER )
        {
            CCore::g_instance->warning( "set_brace faulted on {:p} (função 117)", t );
        }
    }

    static bool lu_was_in_cargo = false;
    static void* lu_canon[ max_trailers ] = {};
    static void* lu_inner[ max_trailers ] = {};
    static float lu_inner_pos[ max_trailers ][ 4 ] = {};

    // 316 - higieniza as correntes de escravo por tick: laco ou elo para
    // carreta morta/fora de classe = corte unico registrado
    void chain_monitor()
    {
        if ( pending.kind != pending_kind::none ) return;
        std::lock_guard< std::recursive_mutex > claim_lk( claim_write_mutex );
        for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            void* visited[ max_trailers ] = {};
            uint32_t visited_n = 0;
            uint32_t depth = 0;
            for ( void* cur = canon[ i ]; cur != nullptr && readable_ptr( cur ); )
            {
                void* slave = readable_ptr( reinterpret_cast< uint8_t* >( cur ) + prism::offsets::trailer_slave )
                    ? prism::offsets::field< void* >( cur, prism::offsets::trailer_slave ) : nullptr;
                if ( slave == nullptr ) break;
                bool ciclo = false;
                for ( uint32_t k = 0; k < visited_n; ++k )
                {
                    if ( visited[ k ] == slave ) { ciclo = true; break; }
                }
                const bool fora = !is_trailer_obj( slave );
                const bool bad = slave == cur || ciclo || fora || ++depth > max_trailers;
                if ( bad )
                {
                    prism::offsets::field< void* >( cur, prism::offsets::trailer_slave ) = nullptr;
                    clear_claim_edge( cur );
                    CCore::g_instance->info( "monitor: elo cortado em {:p} -> {:p} ({})",
                        cur, slave, ciclo || slave == cur ? "laco" : fora ? "fora de classe" : "profundidade" );
                    break;
                }
                visited[ visited_n++ ] = slave;
                cur = slave;
            }
        }
    }

    // reverte a massa da carreta para a nativa — chamado no evento de
    // desatrelamento para ela assentar leve, antes da junta soltar
    void trailer_weight_to_native( void* t )
    {
        const int i = canon_index_of( t );
        if ( i < 0 || !readable_ptr( t ) || !is_trailer_obj( t ) ) return;
        const float base = weight18_native[ i ] > 0.f ? weight18_native[ i ] : weight_native[ i ];
        if ( base <= 0.f ) return;
        void* ch = readable_ptr( reinterpret_cast< uint8_t* >( t ) + 0x1F8 )
            ? prism::offsets::field< void* >( t, 0x1F8 ) : nullptr;
        if ( ch != nullptr && readable_ptr( ch ) )
        {
            prism::offsets::field< float >( ch, 0x18C ) = base;
            weight18_written[ i ] = base;
        }
        prism::offsets::field< float >( t, prism::offsets::trailer_total_mass ) = base;
        weight_written[ i ] = base;
    }

    // 320 - soma o peso do usuario sobre a massa que a carreta empurra para o
    // veiculo da frente; o jogo so recomputa em evento, uma escrita por mudanca
    void weight_watch()
    {
        if ( pending_native_detach != nullptr && joint( pending_native_detach ) != nullptr &&
             GetTickCount64() - pending_native_since > 20000 )
        {
            pending_native_detach = nullptr;
        }
        static const float grip_steps[] = { 1.f, 1.25f, 1.5f, 1.75f, 2.f };
        uint32_t count = 0;
        while ( count < max_trailers && canon[ count ] != nullptr ) ++count;
        const float cargo_total = job_cargo_kg.load( std::memory_order_relaxed );
        if ( cargo_total != last_cargo_total_kg )
        {
            last_cargo_total_kg = cargo_total;
            settings::g_settings.weight_total_kg = static_cast< int32_t >( cargo_total + 0.5f );
            settings::save();
            CCore::g_instance->info( "peso: carga total {:.0f} kg - dividida entre {} carretas",
                static_cast< double >( cargo_total ), count );
        }
        // dolly = engate frontal baixo (langa); semirreboque engata alto (pino-mestre)
        bool dolly[ max_trailers ] = {};
        bool settled[ max_trailers ] = {};
        static uint32_t weight_joint_frames[ max_trailers ] = {};
        uint32_t real_count = 0;
        for ( uint32_t i = 0; i < count; ++i )
        {
            void* t = canon[ i ];
            const bool ok = t != nullptr && readable_ptr( t ) && is_trailer_obj( t );
            const bool jointed = ok && t != pending_native_detach && joint( t ) != nullptr;
            weight_joint_frames[ i ] = jointed ? weight_joint_frames[ i ] + 1 : 0;
            settled[ i ] = weight_joint_frames[ i ] >= 90;
            dolly[ i ] = ok &&
                prism::offsets::field< float >( t, prism::offsets::vehicle_hook_locator + 4 ) < 1.0f;
            if ( !dolly[ i ] ) ++real_count;
        }
        const float share = settings::g_settings.weight_total_kg > 0 && real_count > 0
            ? static_cast< float >( settings::g_settings.weight_total_kg )
                / static_cast< float >( real_count ) : 0.f;
        float tail_mass[ max_trailers ] = {};
        float tail_total = 0.f;
        for ( int i = static_cast< int >( count ) - 1; i >= 0; --i )
        {
            tail_total += weight18_native[ i ] + ( !dolly[ i ] ? share : 0.f );
            tail_mass[ i ] = tail_total;
        }
        for ( uint32_t i = 0; i < max_trailers; ++i )
        {
            void* t = canon[ i ];
            if ( t == nullptr || !readable_ptr( t ) || !is_trailer_obj( t ) )
            {
                weight_native[ i ] = 0.f;
                weight_written[ i ] = 0.f;
                weight18_native[ i ] = 0.f;
                weight18_written[ i ] = 0.f;
                grip_native[ i ] = 0.f;
                grip_written[ i ] = 0.f;
                continue;
            }
            const float cur = prism::offsets::field< float >( t, prism::offsets::trailer_total_mass );
            if ( cur != weight_written[ i ] ) weight_native[ i ] = cur;
            void* ch = readable_ptr( reinterpret_cast< uint8_t* >( t ) + 0x1F8 )
                ? prism::offsets::field< void* >( t, 0x1F8 ) : nullptr;
            const float own = ch != nullptr && readable_ptr( ch )
                ? prism::offsets::field< float >( ch, 0x18C ) : 0.f;
            if ( own != weight18_written[ i ] ) weight18_native[ i ] = own;
            const float want = share > 0.f && !dolly[ i ] && settled[ i ] ? share : 0.f;
            const float target = weight18_native[ i ] > 0.f ? weight18_native[ i ] + want
                : weight_native[ i ];
            if ( cur != target )
            {
                prism::offsets::field< float >( t, prism::offsets::trailer_total_mass ) = target;
                weight_written[ i ] = target;
                CCore::g_instance->info( "peso: slot {} empurra {:.0f} kg (tara {:.0f})",
                    i, static_cast< double >( target ), static_cast< double >( weight18_native[ i ] ) );
            }
            const float target18 = weight18_native[ i ] + want;
            if ( ch != nullptr && target18 > 0.f && own != target18 )
            {
                prism::offsets::field< float >( ch, 0x18C ) = target18;
                weight18_written[ i ] = target18;
                CCore::g_instance->info( "peso: slot {} pesa {:.0f} kg (base {:.0f})",
                    i, static_cast< double >( target18 ), static_cast< double >( weight18_native[ i ] ) );
            }
            void* ws = readable_ptr( reinterpret_cast< uint8_t* >( t ) + 0x150 )
                ? prism::offsets::field< void* >( t, 0x150 ) : nullptr;
            const uint64_t wn = ws != nullptr && readable_ptr( ws )
                ? prism::offsets::field< uint64_t >( ws, 0x178 ) : 0;
            const float grip = wn > 0 && wn <= 32
                ? prism::offsets::field< float >( ws, 0x2A8 ) : 0.f;
            if ( grip != grip_written[ i ] ) grip_native[ i ] = grip;
            const float gtarget = grip_native[ i ] * grip_steps[ settings::g_settings.grip_step ]
                * ( 1.f + tail_mass[ i ] / 10000.f );
            if ( wn > 0 && wn <= 32 && gtarget > 0.f && grip != gtarget )
            {
                prism::offsets::field< float >( ws, 0x2A8 ) = gtarget;
                grip_written[ i ] = gtarget;
                CCore::g_instance->info( "aderencia: slot {} x{:.2f} (base {:.2f})",
                    i, static_cast< double >( gtarget ), static_cast< double >( grip_native[ i ] ) );
            }
        }

        auto* game_actor = CCore::g_instance->get_game_actor();
        void* truck = game_actor != nullptr
            ? prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck ) : nullptr;
        if ( truck == nullptr || !readable_ptr( truck ) || is_trailer_obj( truck ) )
        {
            truck_weight_written = 0.f;
            return;
        }
        void* tws = readable_ptr( reinterpret_cast< uint8_t* >( truck ) + 0x150 )
            ? prism::offsets::field< void* >( truck, 0x150 ) : nullptr;
        const uint64_t twn = tws != nullptr && readable_ptr( tws )
            ? prism::offsets::field< uint64_t >( tws, 0x178 ) : 0;
        const uint64_t axles = twn >= 4 && twn <= 8 && twn % 2 == 0 ? twn / 2 : 0;
        truck_weight_axles = static_cast< int >( axles );
        static const float truck_masses[] = { 0.f, 0.f, 7000.f, 9500.f, 11000.f };
        const float ttarget = axles >= 2 && axles <= 4 ? truck_masses[ axles ] : 0.f;
        void* tch = readable_ptr( reinterpret_cast< uint8_t* >( truck ) + 0x1F8 )
            ? prism::offsets::field< void* >( truck, 0x1F8 ) : nullptr;
        if ( tch == nullptr || !readable_ptr( tch ) ) return;
        const float town = prism::offsets::field< float >( tch, 0x18C );
        truck_weight_written = town;
        if ( ttarget > 0.f && town != ttarget )
        {
            prism::offsets::field< float >( tch, 0x18C ) = ttarget;
            truck_weight_written = ttarget;
            CCore::g_instance->info( "peso: cavalo {:.0f} kg ({} eixos, base {:.0f})",
                static_cast< double >( ttarget ), axles, static_cast< double >( town ) );
        }
        if ( twn > 0 && twn <= 32 )
        {
            const float tgrip = prism::offsets::field< float >( tws, 0x2A8 );
            if ( tgrip != truck_grip_written ) truck_grip_native = tgrip;
            const float truck_load = ( ttarget > 0.f ? ttarget : town ) + tail_total;
            const float ttarget_g = truck_grip_native * grip_steps[ settings::g_settings.grip_step ]
                * ( 1.f + truck_load / 10000.f );
            if ( ttarget_g > 0.f && tgrip != ttarget_g )
            {
                prism::offsets::field< float >( tws, 0x2A8 ) = ttarget_g;
                truck_grip_written = ttarget_g;
                CCore::g_instance->info( "aderencia: cavalo x{:.2f} (base {:.2f})",
                    static_cast< double >( ttarget_g ), static_cast< double >( truck_grip_native ) );
            }
        }
    }

    // evento de configuracao do frete: extrai cargo.mass e cargo.loaded do job
    void weight_telemetry_config( const scs_event_t, const void* const event_info,
        const scs_context_t )
    {
        const auto* cfg = static_cast< const scs_telemetry_configuration_t* >( event_info );
        if ( cfg == nullptr || cfg->id == nullptr || cfg->attributes == nullptr ) return;
        if ( strcmp( cfg->id, SCS_TELEMETRY_CONFIG_job ) != 0 ) return;
        float mass = 0.f;
        bool loaded = true;
        for ( const scs_named_value_t* a = cfg->attributes; a->name != nullptr; ++a )
        {
            if ( strcmp( a->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_cargo_mass ) == 0 &&
                 a->value.type == SCS_VALUE_TYPE_float )
            {
                mass = a->value.value_float.value;
            }
            else if ( strcmp( a->name, SCS_TELEMETRY_CONFIG_ATTRIBUTE_is_cargo_loaded ) == 0 &&
                      a->value.type == SCS_VALUE_TYPE_bool )
            {
                loaded = a->value.value_bool.value;
            }
        }
        const float kg = loaded && mass > 0.f && mass <= 400000.f ? mass : 0.f;
        job_cargo_kg.store( kg, std::memory_order_relaxed );
        CCore::g_instance->info( "peso: job config - carga {:.0f} kg{}", static_cast< double >( kg ),
            loaded ? "" : " (nao embarcada)" );
    }

    void weight_register_events()
    {
        const auto* init_params = CCore::g_instance->get_init_params();
        if ( init_params->register_for_event( SCS_TELEMETRY_EVENT_configuration,
             &weight_telemetry_config, nullptr ) != SCS_RESULT_ok )
        {
            CCore::g_instance->warning( "peso: evento de configuracao indisponivel" );
        }
    }

    // 118 - por frame: vigia o respawn de carga e enfileira o restore
    void coupling_parked_update()
    {
        if ( load_game_active() ) return;
        if ( cables_cmd_due_ms != 0 && GetTickCount64() >= cables_cmd_due_ms )
        {
            cables_cmd_due_ms = 0;
            queue_cmd( "g_trailer_cables_mode 3" );
            CCore::g_instance->info( "cabo: g_trailer_cables_mode 3 passado apos a entrega" );
        }
        chain_monitor();
        weight_watch();
        workshop_respawn_update();
        garage_update();

        // inicio da janela de carga: o carry armado - as posicoes salvas das
        // destacadas atravessam a destruicao do respawn
        if ( in_cargo_window() && !lu_was_in_cargo ) carry_arm_tick = GetTickCount64();
        lu_was_in_cargo = in_cargo_window();

        // a carreta foi destruida e reconstruida: os objetos do canon mudaram -
        // a restauracao dispara NESSE instante, dentro da janela escura,
        // sem contador de frames - a tela ainda cobre o movimento
        bool respawned = false;
        for ( uint32_t i = 0; i < max_trailers; ++i )
        {
            if ( canon[ i ] != lu_canon[ i ] && lu_canon[ i ] != nullptr ) respawned = true;
            // recarga do vazio: a janela escura longa deixa o tick anterior
            // vazio - detecta a chegada do objeto de slot destacado carregado
            if ( lu_canon[ i ] == nullptr && canon[ i ] != nullptr && detached_idx[ i ] )
                respawned = true;
            lu_canon[ i ] = canon[ i ];
        }
        if ( respawned ) restore_parked();

        const uint64_t now_ms = GetTickCount64();
        void* live_inner[ max_trailers ] = {};
        for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            float lp[ 4 ] = {}, lv[ 4 ] = {};
            void* li = nullptr;
            void* t = canon[ i ];
            if ( phys_probe( t, lp, lv, &li ) && li != nullptr )
            {
                live_inner[ i ] = li;
                if ( lu_inner[ i ] != li )
                {
                    if ( lu_inner[ i ] != nullptr )
                    {
                        for ( auto& g : ghost_watch )
                        {
                            if ( g.inner != nullptr ) continue;
                            g.inner = lu_inner[ i ];
                            g.ms = now_ms;
                            g.slot = static_cast< int >( i );
                            for ( int k = 0; k < 4; ++k ) g.pos4[ k ] = lu_inner_pos[ i ][ k ];
                            break;
                        }
                    }
                    lu_inner[ i ] = li;
                    for ( int k = 0; k < 4; ++k ) lu_inner_pos[ i ][ k ] = lp[ k ];
                }
                else
                {
                    for ( int k = 0; k < 4; ++k ) lu_inner_pos[ i ][ k ] = lp[ k ];
                }
            }
            else if ( lu_inner[ i ] != nullptr && !is_trailer_obj( t ) )
            {
                for ( auto& g : ghost_watch )
                {
                    if ( g.inner != nullptr ) continue;
                    g.inner = lu_inner[ i ];
                    g.ms = now_ms;
                    g.slot = static_cast< int >( i );
                    for ( int k = 0; k < 4; ++k ) g.pos4[ k ] = lu_inner_pos[ i ][ k ];
                    break;
                }
                lu_inner[ i ] = nullptr;
            }
        }
        for ( auto& g : ghost_watch )
        {
            if ( g.inner == nullptr || now_ms - g.ms < 3000 || cargo_freeze() ) continue;
            bool leaked = true;
            for ( void* li : live_inner )
                if ( li == g.inner ) { leaked = false; break; }
            if ( leaked )
            {
                [&]()
                {
                    __try
                    {
                        const float* bp = reinterpret_cast< const float* >(
                            static_cast< const uint8_t* >( g.inner ) + 0xA0 );
                        leaked = readable_ptr( g.inner ) &&
                            std::fabs( bp[ 0 ] - g.pos4[ 0 ] ) < 1.f &&
                            std::fabs( bp[ 1 ] - g.pos4[ 1 ] ) < 1.f &&
                            std::fabs( bp[ 2 ] - g.pos4[ 2 ] ) < 1.f;
                    }
                    __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                }();
            }
            if ( leaked )
            {
                [&]()
                {
                    __try
                    {
                        float* bp = reinterpret_cast< float* >( static_cast< uint8_t* >( g.inner ) + 0xA0 );
                        float* bv = reinterpret_cast< float* >( static_cast< uint8_t* >( g.inner ) + 0xD0 );
                        bp[ 1 ] -= 10000.f;
                        for ( int k = 0; k < 4; ++k ) bv[ k ] = 0.f;
                    }
                    __except ( EXCEPTION_EXECUTE_HANDLER ) {}
                }();
                CCore::g_instance->warning( "corpo fantasma de c{} banido", g.slot );
            }
            g.inner = nullptr;
        }

        if ( tp_block_watch > 0 && ( --tp_block_watch == 60 || tp_block_watch == 0 ) )
            dump_chain( tp_block_watch == 0 ? "post-actor-tp-blocked+120f" : "post-actor-tp-blocked+60f" );
        for ( uint32_t i = 0; i < max_trailers; ++i )
        {
            if ( carry_park[ i ] <= 0 || --carry_park[ i ] != 0 ) continue;
            void* t = canon[ i ];
            if ( !cargo_freeze() && t != nullptr && readable_ptr( t ) && joint( t ) == nullptr )
            {
                carry_set_brace( t );
                native_park_detached( t );
                CCore::g_instance->info( "carried slot {} parked natively (landing gear + brake)", i );
            }
        }

        if ( carry_brake_frames > 0 && canon_age >= 10 && !cargo_freeze() )
        {
            --carry_brake_frames;
            for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
            {
                void* t = canon[ i ];
                if ( !is_trailer_obj( t ) || trailer_is_live( t ) ) continue;
                prism::offsets::field< float >( t, prism::offsets::trailer_brake ) = 1.f;
                prism::offsets::field< float >( t, prism::offsets::trailer_service_brake ) = 0.f;
                prism::offsets::field< uint8_t >( t, prism::offsets::trailer_brake_forced ) = 1;
            }
        }
        bool any_hold = false;
        for ( bool h : carry_hold ) any_hold |= h;
        if ( any_hold && ++carry_frames > 900 )
        {
            for ( auto& h : carry_hold ) h = false;
            any_hold = false;
        }
        if ( any_hold && canon_age >= 10 && !cargo_freeze() )
        {
            for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
            {
                void* t = canon[ i ];
                if ( !carry_hold[ i ] || !readable_ptr( t ) || joint( t ) != nullptr ) continue;
                bool seated = true;
                if ( parked_xform_valid[ i ] && trailer_teleport_hook != nullptr )
                {
                    seated = teleport_safe( t, &parked_xform[ i ] );
                    if ( seated ) anchor_valid[ i ] = false;
                }
                mark_detached( t );
                mark_plugin_detached( t );
                carry_hold[ i ] = !seated;
                carry_park[ i ] = 20;
                if ( seated )
                {
                    watch_frames[ i ] = 300;
                    {
                        float p4[ 4 ] = {}, v4[ 4 ] = {};
                        watch_pin_valid[ i ] = phys_probe( t, p4, v4, nullptr );
                        if ( watch_pin_valid[ i ] )
                        {
                            watch_pin[ i ][ 0 ] = parked_xform[ i ].pos.x;
                            watch_pin[ i ][ 1 ] = parked_xform[ i ].pos.y;
                            watch_pin[ i ][ 2 ] = parked_xform[ i ].pos.z;
                            watch_pin[ i ][ 3 ] = p4[ 3 ];
                        }
                        else
                            CCore::g_instance->warning(
                                "watch {}: corpo nao resolvido - sem pregamento", i );
                    }
                    CCore::g_instance->info(
                        "OK: teleporte tardio slot {} -> ({:.1f},{:.1f},{:.1f})",
                        i, parked_xform[ i ].pos.x, parked_xform[ i ].pos.y,
                        parked_xform[ i ].pos.z );
                    CCore::g_instance->info( "carried slot {} respawned jointless - put back at its parked pose", i );
                }
                else
                {
                    CCore::g_instance->warning( "FALHOU: teleporte tardio slot {}", i );
                }
            }
        }
        for ( uint32_t i = 0; i < max_trailers; ++i )
        {
            if ( watch_frames[ i ] <= 0 ) continue;
            --watch_frames[ i ];
            void* t = canon[ i ];
            if ( t == nullptr || !readable_ptr( t ) || !is_trailer_obj( t ) )
            {
                watch_frames[ i ] = 0;
                continue;
            }
            if ( joint( t ) != nullptr )
            {
                watch_frames[ i ] = 0;
                watch_pin_valid[ i ] = false;
                continue;
            }
            if ( watch_pin_valid[ i ] )
                phys_pin( t, watch_pin[ i ] );
        }
        bool in_section = false;
        for ( uint32_t i = 0; i < max_trailers && canon[ i ] != nullptr; ++i )
        {
            void* t = canon[ i ];
            if ( !readable_ptr( t ) ) { detached_idx[ i ] = false; in_section = false; continue; }
            if ( detached_idx[ i ] )
            {
                // a marcada-destacada e cabeca da propria secao (T2 na T1
                // nao e membro dela - e secao separada, o usuario desengatou
                // as duas)
                own_head[ i ] = true;
                if ( joint( t ) == nullptr )
                {
                    in_section = true;
                    rejoined_frames[ i ] = 0;
                    hook_xform_t xf{};
                    if ( !carry_hold[ i ] && hook_world( t, xf ) ) { parked_xform[ i ] = xf; parked_xform_valid[ i ] = true; }
                }
                else
                {
                    in_section = false;
                    if ( !settings::g_settings.cargo_restore || load_game_active() )
                    {
                        rejoined_frames[ i ] = 0;
                    }
                    else if ( ++rejoined_frames[ i ] >= 30 && pending.kind == pending_kind::none )
                    {
                        rejoined_frames[ i ] = 0;
                        if ( sim_is_quiet() )
                        {
                            CCore::g_instance->info( "restoring parked section early (sim suspended)" );
                            restore_parked();
                        }
                        else
                        {
                            queue_op( pending_kind::restore, nullptr, nullptr, false );
                        }
                    }
                }
            }
            else if ( in_section && joint( t ) != nullptr )
            {
                hook_xform_t xf{};
                if ( !carry_hold[ i ] && hook_world( t, xf ) ) { parked_xform[ i ] = xf; parked_xform_valid[ i ] = true; }
            }
            else
            {
                in_section = false;
            }
        }
        for ( uint32_t i = trailer_count; i < max_trailers; ++i )
        {
            // janela do carry: as marcas carregadas sao o estado salvo do
            // descarregamento - os limpadores nao podem apaga-las
            if ( carry_window_active() && detached_idx[ i ] && parked_xform_valid[ i ] )
                continue;
            detached_idx[ i ] = false;
            parked_xform_valid[ i ] = false;
        }

        // a volta do menu desfaz os links que o jogo nao salva - religa a
        // cadeia na ordem da foto, um engate por vez pelo caminho do Atrelar
        if ( reload_frames > 0 )
        {
            --reload_frames;
            if ( reload_frames == 0 )
            {
                for ( auto& p : reload_chain ) p = nullptr;
            }
            else if ( canon_age >= 90 && pending.kind == pending_kind::none &&
                      truck_stopped() && handbrake_ok() )
            {
                for ( uint32_t i = 1; i < max_trailers && reload_chain[ i ] != nullptr; ++i )
                {
                    void* t = reload_chain[ i ];
                    bool gone = canon_index_of( t ) >= 0 || !readable_ptr( t ) ||
                        !is_trailer_obj( t );
                    if ( !gone )
                    {
                        __try
                        {
                            gone = reinterpret_cast< uint64_t >( prism::offsets::field< void* >( t, 0xA0 ) ) != reload_sig[ i ][ 0 ] ||
                                   reinterpret_cast< uint64_t >( prism::offsets::field< void* >( t, 0x150 ) ) != reload_sig[ i ][ 1 ];
                        }
                        __except ( EXCEPTION_EXECUTE_HANDLER ) { gone = true; }
                    }
                    if ( gone || joint( t ) != nullptr )
                    {
                        reload_chain[ i ] = nullptr;
                        continue;
                    }
                    void* parent = reload_chain[ i - 1 ];
                    if ( parent == nullptr || !readable_ptr( parent ) ||
                         joint( parent ) == nullptr )
                    {
                        parent = i < max_trailers ? canon[ i - 1 ] : nullptr;
                    }
                    if ( parent == nullptr || !readable_ptr( parent ) ||
                         joint( parent ) == nullptr ) break;
                    if ( queue_op( pending_kind::connect, t, parent, false ) )
                    {
                        CCore::g_instance->info( "reload: religando elo {} {:p} em {:p}", i, t, parent );
                        reload_chain[ i ] = nullptr;
                    }
                    break;
                }
            }
        }

        if ( rig_armed )
        {
            if ( !settings::g_settings.cargo_restore || load_game_active() )
            {
                rig_armed = false;
            }
            else if ( rig_restore_delay > 0 )
            {
                --rig_restore_delay;
            }
            else if ( pending.kind == pending_kind::none )
            {
                if ( sim_is_quiet() )
                {
                    CCore::g_instance->info( "restoring rig early (sim suspended)" );
                    restore_parked();
                }
                else
                {
                    queue_op( pending_kind::restore, nullptr, nullptr, false );
                }
            }
        }
    }

    // 306 - zera o rastreio interno de load/unload - os objetos velhos morreram no reload
    void loadunload_reset()
    {
        lu_was_in_cargo = false;
        for ( auto& p : lu_canon ) p = nullptr;
        for ( auto& p : lu_inner ) p = nullptr;
        for ( auto& p4 : lu_inner_pos ) { for ( auto& k : p4 ) k = 0.f; }
        for ( auto& p : reload_chain ) p = nullptr;
        reload_frames = 0;
        for ( auto& w : weight_native ) w = 0.f;
        for ( auto& w : weight_written ) w = 0.f;
        for ( auto& w : weight18_native ) w = 0.f;
        for ( auto& w : weight18_written ) w = 0.f;
        for ( auto& w : grip_native ) w = 0.f;
        for ( auto& w : grip_written ) w = 0.f;
        truck_weight_written = 0.f;
        truck_grip_native = 0.f;
        truck_grip_written = 0.f;
        last_cargo_total_kg = -1.f;
    }

    namespace
    {
        const bool fn_idx_reg = []()
        {
            fn_index_add( fn_addr_of( &restore_parked_if_enabled ), 115, "restore_parked_if_enabled" );
            fn_index_add( fn_addr_of( &restore_parked ), 116, "restore_parked" );
            fn_index_add( fn_addr_of( &carry_set_brace ), 117, "carry_set_brace" );
            fn_index_add( fn_addr_of( &coupling_parked_update ), 118, "coupling_parked_update" );
            fn_index_add( fn_addr_of( &chain_monitor ), 316, "chain_monitor" );
            fn_index_add( fn_addr_of( &weight_watch ), 320, "weight_watch" );
            fn_index_add( fn_addr_of( &loadunload_reset ), 306, "loadunload_reset" );
            return true;
        }();
    }
}
