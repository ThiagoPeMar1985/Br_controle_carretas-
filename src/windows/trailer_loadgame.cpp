#include "trailer_shared.hpp"
#include "trailer_coupling_internal.hpp"

#include "core.hpp"
#include "prism/offsets.hpp"

namespace br_carretas
{
    namespace
    {
        bool was_loading = false;

        void* last_truck = nullptr;

        uint64_t world_left_ms = 0;

        void* menu_truck = nullptr;
        void* menu_canon[ max_trailers ] = {};
        uint64_t menu_sig[ max_trailers ][ 2 ] = {};

        // 309 - guarda a identidade do mundo ao sair do estado "no mundo":
        // o cavalo e cada carreta rastreada com a assinatura {+0xA0, +0x150}
        void capture_world_identity( void* truck )
        {
            menu_truck = truck;
            for ( uint32_t i = 0; i < max_trailers; ++i )
            {
                void* t = canon[ i ];
                menu_canon[ i ] = nullptr;
                menu_sig[ i ][ 0 ] = 0;
                menu_sig[ i ][ 1 ] = 0;
                if ( t == nullptr || !readable_ptr( t ) || !is_trailer_obj( t ) ||
                     readable_span( t, 0x158 ) < 0x158 )
                {
                    continue;
                }
                menu_canon[ i ] = t;
                menu_sig[ i ][ 0 ] = prism::offsets::field< uint64_t >( t, 0xA0 );
                menu_sig[ i ][ 1 ] = prism::offsets::field< uint64_t >( t, 0x150 );
            }
        }

        // 310 - o mundo sobreviveu se o cavalo e todas as carretas rastreadas
        // continuam os mesmos objetos vivos - pausa/ida ao menu sem load nao zera
        bool world_unchanged( void* truck )
        {
            if ( truck == nullptr || menu_truck == nullptr || truck != menu_truck ) return false;
            bool any = false;
            for ( uint32_t i = 0; i < max_trailers; ++i )
            {
                void* old = menu_canon[ i ];
                if ( old == nullptr ) continue;
                any = true;
                if ( !readable_ptr( old ) || !is_trailer_obj( old ) ||
                     readable_span( old, 0x158 ) < 0x158 ||
                     prism::offsets::field< uint64_t >( old, 0xA0 ) != menu_sig[ i ][ 0 ] ||
                     prism::offsets::field< uint64_t >( old, 0x150 ) != menu_sig[ i ][ 1 ] )
                {
                    return false;
                }
            }
            return any;
        }
    }

    // 146 - jogo está carregando (fora do mundo)
    bool load_game_active()
    {
        return traffic_game_state == nullptr || *traffic_game_state < 2;
    }

    // 147 - por tick: detecta fim de load e zera o estado do mundo antigo
    void load_game_update()
    {
        const uint64_t now_ms = GetTickCount64();
        void* truck = nullptr;
        if ( auto* ga = CCore::g_instance->get_game_actor() )
        {
            truck = prism::offsets::field< void* >( ga, prism::offsets::game_actor_truck );
        }
        if ( load_game_active() )
        {
            if ( !was_loading )
            {
                capture_world_identity( truck );
                world_left_ms = now_ms;
            }
            was_loading = true;
            return;
        }
        const bool truck_swapped =
            truck != nullptr && last_truck != nullptr && truck != last_truck;
        if ( truck != nullptr ) last_truck = truck;
        if ( !was_loading && !truck_swapped ) return;
        const bool menu_round_trip = was_loading && world_unchanged( truck );
        const bool dip_longo = was_loading && world_left_ms != 0 &&
            now_ms - world_left_ms >= 8000;
        world_left_ms = 0;
        was_loading = false;
        if ( menu_round_trip ) return;

        if ( dip_longo ) carry_arm_tick = 0;
        reset_trailer_state();
        workshop_respawn_discard();
    }
    namespace
    {
        const bool fn_idx_reg = []()
        {
            fn_index_add( fn_addr_of( &load_game_active ), 146, "load_game_active" );
            fn_index_add( fn_addr_of( &load_game_update ), 147, "load_game_update" );
            fn_index_add( fn_addr_of( &capture_world_identity ), 309, "capture_world_identity" );
            fn_index_add( fn_addr_of( &world_unchanged ), 310, "world_unchanged" );
            return true;
        }();
    }
}
