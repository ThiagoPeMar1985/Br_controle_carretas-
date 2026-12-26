#pragma once

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <mutex>
#include <utility>
#include <vector>

#include "../hk_metrics.hpp"

#include "imgui.h"

#include "core.hpp"
#include "hooks/function_hook.hpp"
#include "memory/memory_utils.hpp"
#include "prism/common.hpp"
#include "prism/functions.hpp"
#include "prism/offsets.hpp"
#include "settings/settings.hpp"

#include <winver.h>
#pragma comment( lib, "version.lib" )

namespace br_carretas
{
    constexpr uint32_t max_trailers = 20;

    // ações de botão que escrevem no jogo vão pra fila e rodam na thread do jogo no update()
    void defer_ui_action( std::function< void() > fn );
    void run_deferred_ui_actions();

    struct va_sentinel { uint64_t old_va; uint64_t va; const uint8_t* sig; uint32_t len; };

    inline const va_sentinel va_sentinels[] = {
        // 001 - leitora de cvar inteira
        { 0x1401CBE10, 0x1401d3180, ( const uint8_t* )"\x40\x57\x48\x83\xec\x20\x48\x83\xb9\x20\x01\x00\x00\x00\x48\x8b\xf9\x74\x39\x0f", 20 },
        // 002 - leitora de cvar float
        { 0x1401DB560, 0x1401e2820, ( const uint8_t* )"\x40\x53\x48\x83\xec\x20\x48\x83\xb9\x20\x01\x00\x00\x00\x48\x8b\xd9\x74\x39\x0f", 20 },
        // 003 - despachante de engate nativo
        { 0x1405DCC20, 0x1405db870, ( const uint8_t* )"\x48\x89\x5c\x24\x18\x48\x89\x74\x24\x20\x55\x48\x8d\xac\x24\xd0\xfd\xff\xff\x48", 20 },
        // 004 - religa âncoras de tráfego
        { 0x140623C90, 0x1406232a0, ( const uint8_t* )"\x4c\x6b\x41\x20\x70\x48\x8b\x41\x18\x4c\x03\xc0\x49\x3b\xc0\x74\x2e\x80\x78\x04", 20 },
        // 005 - post_event - dispara evento no jogo
        { 0x140623DA0, 0x1406233b0, ( const uint8_t* )"\x44\x89\x4c\x24\x20\x4c\x89\x44\x24\x18\x48\x89\x54\x24\x10\x55\x57\x41\x56\x48", 20 },
        // 006 - destrutor de carreta
        { 0x1406359E0, 0x14062a990, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20\x8b\xda\x48\x8b\xf9\xe8\x6c\xfe\xff\xff", 20 },
        // 007 - engate vfunc98 impl A
        { 0x140639090, 0x14062e060, ( const uint8_t* )"\x40\x53\x48\x83\xec\x30\x0f\xb6\x44\x24\x68\x48\x8b\xd9\x88\x44\x24\x28\x0f\xb6", 20 },
        // 008 - engate vfunc98 impl B
        { 0x1407890A0, 0x140774a50, ( const uint8_t* )"\x48\x8b\xc4\x48\x89\x58\x18\x55\x56\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x8d", 20 },
        // 009 - desengate vfunc99 impl
        { 0x140789C20, 0x1407755d0, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x30\x48\x8b\x05\x87\x1b\xfa\x02\x48\x8b\xd9", 20 },
        // 010 - set_lines - liga/desliga linhas
        { 0x140874010, 0x140863a60, ( const uint8_t* )"\x40\x57\x41\x56\x48\x83\xec\x58\x44\x0f\xb6\xf2\x48\x8b\xf9\x3a\x91\x5d\x0e\x00", 20 },
        // 011 - apply_cables - aplica cabos
        { 0x1408762E0, 0x140865d30, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xec\x20\x8b\x7c\x24\x50\x41", 20 },
        // 012 - settle da carreta no engate
        { 0x1409FB700, 0x14096e6e0, ( const uint8_t* )"\x48\x8b\xc4\x53\x48\x81\xec\xa0\x00\x00\x00\x0f\x29\x70\xe8\x48\x8d\x50\x88\xf3", 20 },
        // 013 - set_towed - marca carreta rebocada
        { 0x140642080, 0x1406423f0, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89\x74\x24\x18\x57\x48\x81\xec\x80", 20 },
        // 014 - rebuild_lines - reconstrói linhas
        { 0x1408663F0, 0x140866bf0, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xec\x40\x48\x8b\xfa\x48\x8b", 20 },
        // 015 - notify_decoupled - aviso de desengate
        { 0x1408633D0, 0x140863bd0, ( const uint8_t* )"\x48\x83\xec\x48\x80\xb9\x5e\x0e\x00\x00\x00\x0f\x84\xc5\x00\x00\x00\x4c\x8b\x05", 20 },
        // 016 - pre_detach - solta a junta no cavalo
        { 0x140864160, 0x140864960, ( const uint8_t* )"\x48\x85\xd2\x0f\x84\x9e\x00\x00\x00\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x20\x48", 20 },
        // 017 - pair/unpair de conectores
        { 0x1408771A0, 0x140865db0, ( const uint8_t* )"\x48\x89\x4c\x24\x08\x55\x53\x41\x55\x41\x56\x48\x8d\xac\x24\x78\xfe\xff\xff\x48", 20 },
        // 018 - animação do apoio (brace)
        { 0x140636F50, 0x14062bf20, ( const uint8_t* )"\x40\x55\x41\x56\x41\x57\x48\x83\xec\x30\x4c\x8d\xb9\x30\x12\x00\x00\xf3\x0f\x11", 20 },
        // 019 - setter da máscara de luz
        { 0x1409DB4B0, 0x14094d170, ( const uint8_t* )"\x40\x53\x48\x83\xec\x20\x44\x0f\xb6\xc2\x48\x8b\xd9\x38\x91\xa0\x02\x00\x00\x74", 20 },
        // 020 - propagador de luzes
        { 0x140790DC0, 0x14077c6f0, ( const uint8_t* )"\x48\x8b\x81\x58\x10\x00\x00\x89\x91\xa0\x02\x00\x00\x48\x85\xc0\x74\x20\x0f\x1f", 20 },
        // 021 - execute_line do console
        { 0x1401E7F80, 0x1401e81d0, ( const uint8_t* )"\x48\x89\x4c\x24\x08\x55\x41\x54\x41\x55\x48\x8d\xac\x24\x00\xf4\xff\xff\x48\x81", 20 },
        // 022 - geometria de mangueira (por frame)
        { 0x1408653A0, 0x140865ba0, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89\x74\x24\x18\x57\x48\x83\xec\x60", 20 },
        // 023 - gerenciador de tráfego (dado)
        { 0x1436AF7C8, 0x143717168, nullptr, 0 },
        // 024 - estado do jogo (dado: 2 = no mundo)
        { 0x143051820, 0x1432a5670, nullptr, 0 },
        // 025 - cvar g_trailer_cables_mode (dado)
        { 0x142D485C0, 0x142dabfa0, nullptr, 0 },
        // 026 - cvar de settle do engate (dado)
        { 0x142D48200, 0x142dabbe0, nullptr, 0 },
        // 027 - bloco de parâmetros de evento (dado)
        { 0x142733198, 0x1427949E8, nullptr, 0 },
        // 028 - string "@@trailer_coupling@@"
        { 0x14226E368, 0x1422bebb0, ( const uint8_t* )"\x40\x40\x74\x72\x61\x69\x6c\x65\x72\x5f\x63\x6f\x75\x70\x6c\x69\x6e\x67\x40\x40\x00", 21 },
        // 029 - string "@@trailer_decoupling@@"
        { 0x14226E4B0, 0x1422becb8, ( const uint8_t* )"\x40\x40\x74\x72\x61\x69\x6c\x65\x72\x5f\x64\x65\x63\x6f\x75\x70\x6c\x69\x6e\x67\x40\x40", 22 },
        // 240 - cam_set_target - setter real da âncora (vfunc 31)
        { 0x14063C2D0, 0x1406310c0, ( const uint8_t* )"\x4c\x8b\xc1\x48\x8b\x89\xf0\x03\x00\x00\x48\x85\xd2\x74\x18\x8b\x42\x08\xc1\xe8", 20 },
        // 241 - cam_update - update por frame da câmera 2 (vfunc 32)
        { 0x140AC75A0, 0x140a419b0, ( const uint8_t* )"\x48\x8b\xc4\x55\x53\x41\x57\x48\x8d\x6c\x24\x80\x48\x81\xec\x80\x01\x00\x00\x0f", 20 },
        // 242 - combo_length - comprimento do comboio (anda cadeia slave)
        { 0x140789AB0, 0x140775460, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x57\x48\x83\xec\x70\x48\x8b\x99\x58\x10\x00\x00\x48\x8b\xf9", 20 },
        // 243 - posição de engate usada pelo combo_length
        { 0x140789880, 0x140775230, ( const uint8_t* )"\x4c\x8b\xdc\x49\x89\x5b\x10\x49\x89\x73\x18\x57\x48\x81\xec\xb0\x00\x00\x00\x0f", 20 },
        // 244 - gerenciador de câmeras (dado)
        { 0x1436AF830, 0x1437171d8, nullptr, 0 },
        // 245 - vtable da câmera 2 vehicle_behind_rotation_camera (dado)
        { 0x1423126F0, 0x142357540, nullptr, 0 },
        // 246 - despachante de desengate nativo
        { 0x1405DD410, 0x1405dc060, ( const uint8_t* )"\x48\x89\x6c\x24\x18\x48\x89\x74\x24\x20\x57\x48\x81\xec\xa0\x00\x00\x00\x41\x0f", 20 },
        // 247 - correção de flags do ator (anda cadeia, eixo levantado)
        { 0x1405DCBC0, 0x1405db810, ( const uint8_t* )"\x48\x8b\x91\xc8\x00\x00\x00\x45\x32\xc0\x48\x85\xd2\x74\x2c\x4c\x8b\x8a\xc8\x06", 20 },
        // 248 - teleporte do ator (hook: bloqueia com carreta solta)
        { 0x1405DE1E0, 0x1405dce30, ( const uint8_t* )"\x44\x88\x4c\x24\x20\x44\x88\x44\x24\x18\x55\x53\x41\x54\x41\x55\x41\x56\x48\x8d", 20 },
        // 249 - teleporte por carreta
        { 0x140786320, 0x140786810, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x48\x89\x6c\x24\x10\x48\x89\x74\x24\x18\x48\x89\x7c\x24\x20", 20 },
        // 250 - trailer_state_apply - reaplica estado salvo no load
        { 0x1405E14D1, 0x1405e0160, ( const uint8_t* )"\x48\x89\x74\x24\x18\x48\x89\x7c\x24\x20\x55\x48\x8d\x6c\x24\xa9\x48\x81\xec\x90", 20 },
        // 251 - fábrica de registro de carreta estacionada
        { 0x1407B69E0, 0x1407dfce0, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x18\x57\x48\x83\xec\x20\x48\x8b\x35\xd2\x74", 20 },
        // 252 - gerenciador de registros estacionados (dado) - o real, onde a
        // fabrica insere (FALHAS: o 0x...FB0 e o gerenciador de trafego, vazio)
        { 0x1436AF828, 0x1437172e0, nullptr, 0 },
        // 253 - purecall do CRT - alvo do crash tracer
        { 0x141D23610, 0x141d58a90, ( const uint8_t* )"\x48\x83\xec\x28\x48\x8b\x05\xfd\xfa\x33\x01\x48\x85\xc0\x74\x06\xff\x15\x12\xce", 20 },
        // 254 - RIP da leitura de curva de navegação (emula xmm5=0)
        { 0x141BEA1C5, 0x141a9729b, ( const uint8_t* )"\xf3\x0f\x10\x2c\x8f\xf3\x0f\x10\x74\x8f\x08\x41\x0f\xb6\x04\x00\xf3\x0f\x59\xdd", 20 },
        // 255 - retorno do broadcast de freio real (+0x180)
        { 0x14064B7EF, 0x1406406ef, ( const uint8_t* )"\x48\x8b\x8b\x80\x15\x00\x00\x0f\xb6\x93\x64\x07\x00\x00\x48\x8b\x01\xff\x90\x88", 20 },
        // 256 - retorno do broadcast de freio forçado (+0x188)
        { 0x14064B806, 0x140640706, ( const uint8_t* )"\x0f\x28\x7c\x24\x50\x44\x0f\x28\x44\x24\x40\x48\x83\xc4\x70\x5b\xc3\xcc\xcc\xcc", 20 },
        // 257 - cvar g_traffic (dado)
        { 0x142D45500, 0x142da8da0, nullptr, 0 },
        // 266 - phys_link - link físico (recusa ciclo)
        { 0x140919680, 0x1412bfba0, ( const uint8_t* )"\x48\x89\x5c\x24\x10\x57\x48\x83\xec\x40\x48\x8b\xfa\x48\x8b\xd9\x48\x85\xd2\x74", 20 },
        // 267 - joint_walk - caminhada de juntas (auto-recursiva)
        { 0x1409555F0, 0x1412c0850, ( const uint8_t* )"\x48\x8b\xc4\x57\x48\x81\xec\xe0\x00\x00\x00\x48\x89\x58\x08\x48\x8b\xf9\x48\x89\x70", 20 },
        // 269 - lane_obstacle_insert - inserção ordenada de obstáculo
        { 0x14094DFC0, 0x1412b9610, ( const uint8_t* )"\x48\x89\x5c\x24\x20\x56\x48\x83\xec\x60\x8b\x41\x10\x48\x8b\xd9\xc1\xe8\x15\x24", 20 },
        // 270 - lane_obstacle_resolve - resolve handle -> elemento (toda consulta ordenada passa aqui)
        { 0x14096AAB0, 0x14096b250, ( const uint8_t* )"\x48\x83\xec\x48\x8b\x51\x14\x48\x8b\x49\x08\xff\xca\x48\x3b\x51\x10\x73", 17 },
        // 271 - lane_obstacle_scan - varredura linear de obstáculos do nó
        { 0x1412B85A0, 0x1412b9de0, ( const uint8_t* )"\x48\x8b\xc4\x48\x89\x58\x08\x48\x89\x70\x18\x55\x57\x41\x56\x48\x8d\x68\xb8", 18 },
        // 272 - chain_accum - somador recursivo da corrente física (+0x68)
        { 0x141248750, 0x141249f90, ( const uint8_t* )"\x40\x53\x48\x83\xec\x20\x48\x8b\xd9\x48\x8b\x49\x68\x48\x85\xc9\x75\x0b\xf3\x0f", 20 },
        // 273 - lane_obstacle_sort - reordena a lista de obstáculos por posição
        { 0x1412B7A20, 0x1412b9260, ( const uint8_t* )"\x40\x53\x56\x48\x83\xec\x68\x8b\x41\x10\x48\x8b\xda\x0f\x29\x74\x24\x50\x48\x8b", 20 },
        // 285 - lane_obstacle_query - consulta do obstáculo mais próximo (lia dono sem checar nulo)
        { 0x1412B8AC0, 0x1412ba300, ( const uint8_t* )"\x48\x8b\xc4\x48\x89\x58\x08\x48\x89\x70\x18\x55\x57\x41\x56\x48\x8d\x68\xa8", 18 },
        // 286 - chain_maint - mantenedor por-nó: re-deriva +0x68 do owner e chama joint_walk
        { 0x1412B9AC0, 0x1412bb300, ( const uint8_t* )"\x48\x8b\xc4\x53\x55\x57\x48\x81\xec\xa0\x00\x00\x00\x81\xa1\x44\x02\x00\x00\x37", 20 },
        // 287 - sec_occupants - rebuild da tabela de elementos da seção (itera o registro de tipos)
        { 0x14153E870, 0x1415400b0, ( const uint8_t* )"\x48\x89\x5c\x24\x18\x55\x56\x57\x41\x56\x41\x57\x48\x83\xec\x20\x48\x8b\x42\x08", 20 },
        // 288 - sec_kind_resolve - resolve tipo -> registro de elementos
        { 0x1401E7600, 0x1401e7810, ( const uint8_t* )"\x48\x83\xec\x48\x48\x3b\x15\xbd\x4a\x5b\x02\x73\x13\x48\x69\xc2\x28\x01\x00\x00", 20 },
        // 289 - registro de elementos default (dado: usado quando o tipo é 0xFFFF)
        { 0x1427BB558, 0x14279d558, nullptr, 0 },
        // 290 - chain_walk - validador recursivo da corrente física (+0x68)
        { 0x141284AE0, 0x141284ae0, ( const uint8_t* )"\x48\x89\x5c\x24\x08\x48\x89\x74\x24\x10\x57\x48\x83\xec\x20\x48\x8b\xda\x49\x8b\xf8\x48\x8b\x52\x68", 24 },
        // 291 - chain_look - buscador de nó que anda +0x68 em laço e congela num anel
        { 0x1412FB6D0, 0x1412fb6d0, ( const uint8_t* )"\x48\x8b\xc4\x48\x89\x58\x08\x48\x89\x70\x10\x48\x89\x78\x18\x4c\x89\x70\x20\x55\x48\x8d\x68\xa1", 24 },
        // 292 - node_unlink - desliga nó de lista intrusiva; quebra quando a
        // flag "na lista" (+0x44) ficou ligada com prev/next zerados
        { 0x140237A10, 0x140237a10, ( const uint8_t* )"\x40\x53\x48\x83\xec\x20\x8b\x41\x44\x48\x8b\xd9\xc1\xe8\x02\xa8\x01\x75\x11\xe8", 20 },
    };

    // 030 - confere o endereço fixo contra a assinatura (cache por chamada)
    inline uint64_t validated_va( const uint64_t old_va )
    {
        static constexpr uint32_t cache_n = 80;
        static uint64_t cache_old[ cache_n ] = {};
        static uint64_t cache_val[ cache_n ] = {};
        static uint32_t cache_used = 0;
        for ( uint32_t i = 0; i < cache_used; ++i )
        {
            if ( cache_old[ i ] == old_va ) return cache_val[ i ];
        }
        uint64_t v = 0;
        for ( const auto& s : va_sentinels )
        {
            if ( s.old_va == old_va )
            {

                v = memory::offset_bytes_match( s.va, s.sig, s.len )
                    ? memory::get_address_from_offset( s.va ) : 0;
                break;
            }
        }
        if ( cache_used < cache_n )
        {
            cache_old[ cache_used ] = old_va;
            cache_val[ cache_used ] = v;
            ++cache_used;
        }
        if ( v == 0 && CCore::g_instance != nullptr )
        {
            CCore::g_instance->warning(
                "endereco fixo 0x{:X} nao confirmado neste exe - recurso desligado", old_va );
        }
        return v;
    }

    // 031 - portão do build: todas as assinaturas batem com o exe
    inline bool expected_build()
    {
        static const int8_t verdict = []() -> int8_t {
            for ( const auto& s : va_sentinels )
            {
                if ( !memory::offset_bytes_match( s.va, s.sig, s.len ) )
                {
                    if ( CCore::g_instance != nullptr )
                    {
                        CCore::g_instance->error(
                            "Build do jogo nao reconhecido (enderecos fixos divergiram) - recursos de endereco fixo desligados" );
                    }
                    return 0;
                }
            }
            return 1;
        }();
        return verdict == 1;
    }

    struct vq_entry { uintptr_t base; uintptr_t end; uint32_t tick; uint8_t ok; };
    inline thread_local vq_entry vq_cache[ 64 ] = {};

    // invalida o cache de legibilidade (o jogo pode ter desmapeado memoria)
    inline void vq_flush()
    {
        memset( vq_cache, 0, sizeof( vq_cache ) );
    }

    // 032 - ponteiro é legível e comprometido
    inline bool readable_ptr( const void* p )
    {
        if ( p == nullptr ) return false;
        const auto addr = reinterpret_cast< uintptr_t >( p );
        vq_entry& e = vq_cache[ ( static_cast< uint32_t >( addr >> 12 ) * 2654435761u ) >> 26 ];
        const uint32_t now = GetTickCount();
        if ( addr >= e.base && addr < e.end && now - e.tick < ( e.ok != 0 ? 1500u : 200u ) )
        {
            return e.ok != 0;
        }
        MEMORY_BASIC_INFORMATION mbi{};
        const bool ok = VirtualQuery( p, &mbi, sizeof( mbi ) ) != 0 && mbi.State == MEM_COMMIT &&
            ( mbi.Protect & ( PAGE_NOACCESS | PAGE_GUARD ) ) == 0;
        e.base = ok ? reinterpret_cast< uintptr_t >( mbi.BaseAddress ) : ( addr & ~static_cast< uintptr_t >( 0xFFF ) );
        e.end = e.base + ( ok ? mbi.RegionSize : 0x1000 );
        e.tick = now;
        e.ok = ok ? 1 : 0;
        return ok;
    }

    // 033 - quantos bytes legíveis seguem o ponteiro
    inline uintptr_t readable_span( const void* p, const uintptr_t want )
    {
        if ( p == nullptr ) return 0;
        const auto base = reinterpret_cast< uintptr_t >( p );
        uintptr_t span = 0;
        MEMORY_BASIC_INFORMATION mbi{};
        while ( span < want &&
            VirtualQuery( reinterpret_cast< void* >( base + span ), &mbi, sizeof( mbi ) ) != 0 &&
            mbi.State == MEM_COMMIT && ( mbi.Protect & ( PAGE_NOACCESS | PAGE_GUARD ) ) == 0 )
        {
            const auto region_end = reinterpret_cast< uintptr_t >( mbi.BaseAddress ) + mbi.RegionSize;
            span = region_end > base ? region_end - base : 0;
        }
        return span < want ? span : want;
    }

    // base do exe fixa: GetModuleHandle por chamada disputa a loader lock no streaming
    inline uint64_t exe_base()
    {
        static const uint64_t base = reinterpret_cast< uint64_t >( GetModuleHandle( nullptr ) );
        return base;
    }

    // 034 - ponteiro parece um objeto do jogo (vtable dentro do exe)
    inline bool plausible_object( const void* p )
    {
        if ( !readable_ptr( p ) ) return false;
        __try
        {
            const auto vtbl = *reinterpret_cast< const uint64_t* >( p );
            return vtbl >= exe_base() && vtbl < exe_base() + 0x4000000;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return false;
    }

    // 035 - o slot da vtable aponta pra código do exe
    inline bool plausible_vfunc( const void* obj, const uint32_t slot )
    {
        if ( !plausible_object( obj ) ) return false;
        const auto* vtbl = *reinterpret_cast< void* const* const* >( obj );
        const auto fn = reinterpret_cast< uint64_t >( vtbl[ slot ] );
        return fn >= exe_base() && fn < exe_base() + 0x2000000;
    }

    // 036 - o ponteiro é objeto-carreta de verdade (vfunc 99)
    inline bool is_trailer_obj( const void* p )
    {
        if ( !plausible_object( p ) ) return false;
        const auto* vtbl = *reinterpret_cast< const uint64_t* const* >( p );
        return vtbl[ 99 ] == validated_va( 0x140789C20 );
    }

    template < typename F, typename... A >
    // 037 - chama um slot da vtable
    auto vcall( void* object, const uint32_t slot, A&&... args )
    {
        auto* vtbl = *reinterpret_cast< void*** >( object );
        return reinterpret_cast< F* >( vtbl[ slot ] )( object, std::forward< A >( args )... );
    }

    // 038 - junta física da carreta (+0xFE0)
    inline void* joint( void* trailer )
    {
        void* out = nullptr;
        __try
        {
            out = prism::offsets::field< void* >( trailer, prism::offsets::trailer_physics_joint );
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return out;
    }

    // 270 - escreve o link slave só se a cadeia resultante não fechar ciclo
    inline bool slave_link_write( void* owner, void* child )
    {
        if ( !readable_ptr( owner ) || child == owner ) return false;
        if ( child != nullptr )
        {
            void* seen[ max_trailers * 4 ] = {};
            uint32_t n = 0;
            for ( void* t = child; t != nullptr; )
            {
                if ( t == owner ) return false;
                bool dup = false;
                for ( uint32_t k = 0; k < n; ++k ) dup |= seen[ k ] == t;
                if ( dup || n >= max_trailers * 4 ) return false;
                seen[ n++ ] = t;
                if ( !readable_ptr( t ) ||
                     !readable_ptr( static_cast< uint8_t* >( t ) + prism::offsets::trailer_slave ) )
                {
                    break;
                }
                t = prism::offsets::field< void* >( t, prism::offsets::trailer_slave );
            }
        }
        prism::offsets::field< void* >( owner, prism::offsets::trailer_slave ) = child;
        return true;
    }

    // 039 - dados de eixo direcional da carreta
    inline prism::vehicle_wheel_steering_data_t* steering_data( void* trailer )
    {
        return trailer == nullptr ? nullptr
            : prism::offsets::field< prism::vehicle_wheel_steering_data_t* >(
                trailer, prism::offsets::trailer_steering_data );
    }

    inline std::shared_ptr< CFunctionHook > brake_chain_setter_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > brake_setter_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > svc_brake_chain_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > svc_brake_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > forced_chain_setter_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > forced_setter_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > wheel_brake_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > set_individual_steering_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > crashes_when_disconnected_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > connect_slave_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > pre_detach_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > detach_dispatch_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > attach_dispatch_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > trailer_state_apply_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > trailer_teleport_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > actor_teleport_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > lane_obstacle_insert_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > lane_obstacle_resolve_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > lane_obstacle_scan_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > lane_obstacle_query_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > lane_obstacle_sort_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > sec_occupants_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > combo_length_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > cam_set_target_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > cam_update_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > lamp_mask_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > lamp_propagate_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > trailer_dtor_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > set_lines_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > apply_cables_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > hose_update_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > rebuild_lines_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > joint_walk_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > phys_link_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > chain_accum_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > chain_maint_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > chain_walk_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > chain_look_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > node_unlink_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > purecall_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > trigger_action_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > trailer_disconnect_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > trailer_connect_hook = nullptr;
    inline std::shared_ptr< CFunctionHook > trailer_connect_hook2 = nullptr;

    inline void* trailers[ max_trailers ] = {};
    inline uint32_t trailer_count = 0;

    // 040 - posição da carreta na lista atual
    inline int index_of( const void* trailer )
    {
        for ( uint32_t i = 0; i < trailer_count; ++i )
            if ( trailers[ i ] == trailer ) return static_cast< int >( i );
        return -1;
    }

    inline void* detached_trailers[ max_trailers ] = {};

    // 041 - carreta tem marca de desatrelada
    inline bool is_detached( const void* trailer )
    {
        for ( const void* d : detached_trailers ) if ( d == trailer ) return true;
        return false;
    }

    inline std::atomic< bool > lane_guard_on{ false };
    inline std::atomic< uint32_t > sec_prune_until{ 0 };
    inline std::atomic< uint32_t > lane_write_after{ 0 };
    inline std::atomic< uint32_t > lane_monitor_until{ 0 };

    // a poda do registro de seção só vive 2s por evento de atrelar/desatrelar
    inline void arm_sec_prune()
    {
        sec_prune_until.store( GetTickCount() + 2000, std::memory_order_release );
    }

    inline uint64_t pp_count = 0, pp_gap_tsc = 0, pp_in_tsc = 0;
    extern uint32_t lane_prune_frames;

    // ponto único de arm - checkbox desligado nunca arma a guarda
    inline void arm_lane_guard()
    {
        if ( !settings::g_settings.cargo_restore ) return;
        lane_guard_on.store( true, std::memory_order_release );
        lane_prune_frames = 1;
        lane_write_after.store( GetTickCount() + 500, std::memory_order_release );
        lane_monitor_until.store( GetTickCount() + 10000, std::memory_order_release );
        arm_sec_prune();
    }

    // 042 - marca a carreta como desatrelada
    inline void mark_detached( void* trailer )
    {
        arm_lane_guard();
        for ( void*& d : detached_trailers ) if ( d == nullptr ) { d = trailer; return; }
    }

    // 043 - tira a marca de desatrelada
    inline void unmark_detached( const void* trailer )
    {
        for ( void*& d : detached_trailers ) if ( d == trailer ) d = nullptr;
    }

    inline void* plugin_detached[ max_trailers ] = {};

    // 044 - desatrelada pelos controles do plugin
    inline bool is_plugin_detached( const void* trailer )
    {
        for ( const void* d : plugin_detached ) if ( d == trailer ) return true;
        return false;
    }

    // 045 - marca desatrelada pelo plugin
    inline void mark_plugin_detached( void* trailer )
    {
        arm_lane_guard();
        for ( void*& d : plugin_detached ) if ( d == nullptr ) { d = trailer; return; }
    }

    // 046 - tira a marca do plugin
    inline void unmark_plugin_detached( const void* trailer )
    {
        for ( void*& d : plugin_detached ) if ( d == trailer ) d = nullptr;
    }

    // 047 - o ponteiro é uma carreta rastreada
    inline bool is_tracked_trailer( const void* p )
    {
        for ( uint32_t i = 0; i < trailer_count; ++i )
            if ( trailers[ i ] == p ) return true;
        return is_detached( p ) || is_plugin_detached( p );
    }

    inline void* truck_towed = nullptr;

    inline void* pending_native_detach = nullptr;
    inline uint32_t pending_native_age = 0;
    inline uint64_t pending_native_since = 0;

    inline void* pending_orphans[ max_trailers ] = {};
    inline uint64_t orphan_sig[ max_trailers ][ 2 ] = {};
    inline uint32_t orphan_delay = 0;

    // foto da cadeia engatada no reset - o reload do jogo devolve so cavalo+T0
    // e os elos T1+ voltam soltos; a assinatura confirma que o objeto nao foi reciclado
    inline void* reload_chain[ max_trailers ] = {};
    inline uint64_t reload_sig[ max_trailers ][ 2 ] = {};
    inline uint32_t reload_frames = 0;

    alignas( 64 ) inline uint64_t lane_insert_calls = 0;
    alignas( 64 ) inline uint64_t combo_len_calls = 0;
    alignas( 64 ) inline uint64_t joint_walk_calls = 0;
    alignas( 64 ) inline uint64_t park_calls = 0;
    alignas( 64 ) inline uint64_t notify_calls = 0;
    alignas( 64 ) inline uint64_t wheel_solver_calls = 0;
    alignas( 64 ) inline uint64_t ins_tsc = 0;
    alignas( 64 ) inline uint64_t ws_tsc = 0;
    alignas( 64 ) inline uint64_t jw_tsc = 0;
    alignas( 64 ) inline uint64_t ins_all_tsc = 0;
    alignas( 64 ) inline uint64_t steering_calls = 0;
    alignas( 64 ) inline uint64_t steer_tsc = 0;
    alignas( 64 ) inline uint64_t ins_canon_calls = 0;
    alignas( 64 ) inline uint64_t ins_ref_calls = 0;
    struct ins_type_bin { uint32_t type; uint64_t count; };
    inline ins_type_bin ins_type_bins[ 8 ] = {};

    inline bool canon_was_jointed[ max_trailers ] = {};

    // lei de escrita: tentativas consecutivas do pino no mesmo claim -
    // o jogo zerando 3x seguidas = estado invalido no modelo dele, para de brigar
    inline uint32_t pin_retry[ max_trailers ] = {};
    inline uint32_t pin_retry_fallback = 0;
    inline void* pin_last_tail[ max_trailers ] = {};
    inline void* pin_last_tail_fallback = nullptr;

    inline bool lines_torn[ max_trailers ] = {};

    inline std::atomic< bool > native_chain_call_active{ false };

    inline std::atomic< int > phys_link_dump{ 0 };

    inline std::atomic< uint64_t > phys_log_until{ 0 };

    inline std::atomic< uint64_t > maint_calls{ 0 };

    inline uint64_t maint_seen_gen = 0;
    inline void* maint_seen[ 256 ] = {};
    inline uint64_t maint_seen_at[ 256 ] = {};

    inline void* ins_links_seen[ 64 ] = {};

    inline void arm_phys_log()
    {
        phys_log_until.store( GetTickCount64() + 90000, std::memory_order_release );
        ++maint_seen_gen;
        for ( void*& s : maint_seen ) s = nullptr;
        for ( void*& s : ins_links_seen ) s = nullptr;
    }

    inline void* phys_last_parent = nullptr;
    inline void* phys_last_child = nullptr;

    inline void* phys_seen_parents[ 8 ] = {};
    inline void* phys_node_of[ max_trailers ] = {};

    // registra pai visto em phys_link - ponto de entrada pra andar a corrente
    inline void note_phys_parent( void* p )
    {
        if ( p == nullptr ) return;
        for ( const void* s : phys_seen_parents ) if ( s == p ) return;
        for ( void*& s : phys_seen_parents ) if ( s == nullptr ) { s = p; return; }
    }

    inline std::recursive_mutex claim_write_mutex;

    inline std::atomic< bool > convoy_refresh_requested{ false };

    inline uint32_t canon_jointless_frames[ max_trailers ] = {};

    inline float saved_traffic = -1.f;

    inline uint32_t expected_trailers = 0;

    inline std::atomic< bool > traffic_detach_done{ false };

    enum class pending_kind { none, connect, disconnect, restore };

    struct pending_op
    {
        pending_kind kind = pending_kind::none;
        void* trailer = nullptr;
        void* parent = nullptr;
        bool parent_is_truck = false;

        uint32_t delay = 0;
    };

    inline pending_op pending;

    inline char pending_cmd[ 64 ] = {};
    inline std::atomic< bool > pending_cmd_queued{ false };

    // 048 - enfileira um comando de console
    inline void queue_cmd( const char* text )
    {
        std::strncpy( pending_cmd, text, sizeof( pending_cmd ) - 1 );
        pending_cmd[ sizeof( pending_cmd ) - 1 ] = '\0';
        pending_cmd_queued.store( true, std::memory_order_release );
    }

    // 049 - enfileira engate/desengate pro thread de física
    inline bool queue_op( const pending_kind kind, void* trailer, void* parent,
        const bool parent_is_truck, const uint32_t delay = 0 )
    {
        if ( pending.kind != pending_kind::none )
        {
            CCore::g_instance->warning( "Outro engate/desengate ainda está em andamento" );
            return false;
        }
        pending = { kind, trailer, parent, parent_is_truck, delay };
        CCore::g_instance->info( "fn049 fila+ kind={} trailer={:p} parent={:p} truck={} delay={}",
                                 static_cast< int >( kind ), trailer, parent,
                                 parent_is_truck ? 1 : 0, delay );
        return true;
    }

    alignas( 64 ) inline uint64_t sim_heartbeat = 0;
    alignas( 64 ) inline uint64_t sim_heartbeat_seen = 0;
    alignas( 64 ) inline uint32_t sim_dead_frames = 0;
    alignas( 64 ) inline bool sim_hb_expected = false;
    alignas( 64 ) inline uint64_t sim_thread_id = 0;
    alignas( 64 ) inline uint64_t ui_heartbeat = 0;
    alignas( 64 ) inline uint64_t ui_thread_id = 0;

    // 050 - batimento do thread de física
    inline void pump_sim_heartbeat()
    {
        sim_thread_id = GetCurrentThreadId();
        ++sim_heartbeat;
    }

    // 051 - vigia se o sim continua rodando. o batimento so e chamado por
    // carreta engatada: sem engate (ou sem o gancho) o silencio e legitimo
    inline void watch_sim_heartbeat()
    {
        const uint64_t hb = sim_heartbeat;
        sim_dead_frames = ( hb == sim_heartbeat_seen ) ? sim_dead_frames + 1 : 0;
        if ( !sim_hb_expected ) sim_dead_frames = 0;
        sim_heartbeat_seen = hb;
    }

    // 052 - sim está parado - seguro executar inline
    inline bool sim_is_quiet()
    {
        return GetCurrentThreadId() == sim_thread_id || sim_dead_frames >= 30;
    }

    struct hook_xform_t
    {
        float3_t pos;
        float pad;
        quat_t quat;
    };

    // 053 - transform do veículo no mundo (vfunc 0xF8)
    inline bool hook_world( void* vehicle, hook_xform_t& out )
    {
        alignas( 16 ) uint8_t buf[ 0x20 ]{};

        if ( !plausible_vfunc( vehicle, 0xF8 / 8 ) ) return false;
        void* p = nullptr;
        __try { p = vcall< prism::vehicle_get_transform_fn >( vehicle, 0xF8 / 8, buf ); }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return false; }
        if ( p == nullptr || !readable_ptr( p ) ) return false;
        std::memcpy( &out, p, sizeof( out ) );
        return std::isfinite( out.pos.x ) && std::isfinite( out.pos.y ) && std::isfinite( out.pos.z ) &&
            std::fabs( out.pos.x ) < 1e6f && std::fabs( out.pos.z ) < 1e6f;
    }

    extern void* canon[ max_trailers ];

    inline void* tp_fault_trailer = nullptr;
    inline uint64_t tp_fault_ms = 0;

    // 262 - despeja os campos crus das listas internas quando o teleporte falha
    inline void dump_node_lists( void* trailer )
    {
        if ( !readable_ptr( trailer ) ) return;
        __try
        {
            const auto* vtbl = *reinterpret_cast< const uint64_t* const* >( trailer );
            CCore::g_instance->dlog( settings::logcat::teleport,
                "node dump {:p} trailer={} vtbl={:p} v99={:#x}", trailer,
                is_trailer_obj( trailer ), static_cast< const void* >( vtbl ), vtbl[ 99 ] );
            for ( int off = 0x28; off <= 0x78; off += 8 )
            {
                void* v = *reinterpret_cast< void** >( static_cast< uint8_t* >( trailer ) + off );
                CCore::g_instance->dlog( settings::logcat::teleport, "  +0x{:X} = {:p}", off, v );
            }
            for ( int li = 0; li < 2; ++li )
            {
                auto* desc = static_cast< uint8_t* >( trailer ) + 0x30 + li * 0x28;
                void** begin = *reinterpret_cast< void*** >( desc + 0x8 );
                if ( readable_span( begin, 0x80 ) < 0x80 ) continue;
                CCore::g_instance->dlog( settings::logcat::teleport,
                    "list {} begin={:p}:", li, static_cast< void* >( begin ) );
                for ( int r = 0; r < 16; ++r )
                {
                    CCore::g_instance->dlog( settings::logcat::teleport, "  [{}] {:p}", r, begin[ r ] );
                }
            }
            for ( uint32_t i = 0; i < max_trailers; ++i )
            {
                void* healthy = canon[ i ];
                if ( healthy == trailer || !is_trailer_obj( healthy ) ) continue;
                CCore::g_instance->dlog( settings::logcat::teleport,
                    "healthy c{} {:p}:", i, healthy );
                for ( int off = 0x30; off <= 0x70; off += 8 )
                {
                    void* v = *reinterpret_cast< void** >( static_cast< uint8_t* >( healthy ) + off );
                    CCore::g_instance->dlog( settings::logcat::teleport, "  +0x{:X} = {:p}", off, v );
                }
                break;
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER )
        {
            CCore::g_instance->warning( "node list dump faulted on {:p}", trailer );
        }
    }

    // 261 - remove nós-filhos mortos das duas listas internas que o teleporte percorre (+0x30/+0x58)
    inline int repair_node_lists( void* trailer )
    {
        if ( !readable_ptr( trailer ) ) return 0;
        int removed = 0;
        __try
        {
            for ( int li = 0; li < 2; ++li )
            {
                auto* desc = static_cast< uint8_t* >( trailer ) + 0x30 + li * 0x28;
                void** begin = *reinterpret_cast< void*** >( desc + 0x8 );
                const uint64_t count = *reinterpret_cast< uint64_t* >( desc + 0x10 );
                if ( begin == nullptr || count == 0 || count > 0x1000 ) continue;
                if ( readable_span( begin, count * sizeof( void* ) ) < count * sizeof( void* ) ) continue;
                uint64_t w = 0;
                for ( uint64_t r = 0; r < count; ++r )
                {
                    void* node = begin[ r ];
                    bool ok = readable_ptr( node );
                    if ( ok )
                    {
                        void* sub = *reinterpret_cast< void** >( static_cast< uint8_t* >( node ) + 0x20 );
                        ok = readable_ptr( sub );
                    }
                    if ( ok ) begin[ w++ ] = node; else ++removed;
                }
                *reinterpret_cast< uint64_t* >( desc + 0x10 ) = w;
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return removed;
    }

    inline void* tp_wait_trailer = nullptr;
    inline uint64_t tp_wait_ms = 0;
    struct tp_wait_ent { void* t; uint64_t ms; };

    // 265 - confere se as listas de nós internas da carreta estão prontas pro teleporte
    inline bool node_lists_sane( void* trailer )
    {
        if ( !readable_ptr( trailer ) ) return false;
        __try
        {
            for ( int li = 0; li < 2; ++li )
            {
                auto* desc = static_cast< uint8_t* >( trailer ) + 0x30 + li * 0x28;
                void** begin = *reinterpret_cast< void*** >( desc + 0x8 );
                const uint64_t count = *reinterpret_cast< uint64_t* >( desc + 0x10 );
                if ( count > 0x1000 ) return false;
                if ( count == 0 ) continue;
                if ( readable_span( begin, count * sizeof( void* ) ) < count * sizeof( void* ) ) return false;
                for ( uint64_t r = 0; r < count; ++r )
                {
                    void* node = begin[ r ];
                    if ( !readable_ptr( node ) ) return false;
                    if ( !readable_ptr( *reinterpret_cast< void** >( static_cast< uint8_t* >( node ) + 0x20 ) ) )
                        return false;
                }
            }
            return true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return false; }
    }

    inline bool cargo_freeze();

    using teleport_write_fn = void __fastcall( void* /*trailer*/, void* /*transform*/, uint8_t );

    // 263 - a carreta terminou de ser reconstruída? confere tudo que a
    // vfunc+0x2A8 toca: nó raiz, chassis e os elementos dos três arrays internos
    inline bool teleport_ready( void* trailer )
    {
        __try
        {
            if ( !readable_ptr( prism::offsets::field< void* >( trailer, 0x200 ) ) ) return false;
            if ( !plausible_object( prism::offsets::field< void* >( trailer, 0x30 ) ) ) return false;
            void* second = prism::offsets::field< void* >( trailer, 0x478 );
            if ( second != nullptr && !plausible_object( second ) ) return false;
            const uint32_t lists[ 3 ][ 2 ] = { { 0x218, 0x220 }, { 0x530, 0x538 }, { 0x1020, 0x1028 } };
            for ( uint32_t k = 0; k < 3; ++k )
            {
                void** begin = prism::offsets::field< void** >( trailer, lists[ k ][ 0 ] );
                const uint64_t count = prism::offsets::field< uint64_t >( trailer, lists[ k ][ 1 ] );
                if ( count == 0 ) continue;
                if ( count > 0x100 || begin == nullptr ||
                     readable_span( begin, count * sizeof( void* ) ) < count * sizeof( void* ) )
                    return false;
                for ( uint64_t i = 0; i < count; ++i )
                {
                    void* e = begin[ i ];
                    if ( k == 0 )
                    {
                        if ( readable_span( e, 0x68 ) < 0x68 ||
                             !plausible_object( *static_cast< void** >( e ) ) ) return false;
                    }
                    else if ( k == 1 )
                    {
                        if ( !readable_ptr( e ) ||
                             readable_span( static_cast< uint8_t* >( e ) + 0x30, 4 ) < 4 ) return false;
                    }
                    else if ( !plausible_object( e ) ) return false;
                }
            }
            return true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) { return false; }
    }

    // 264 - diagnóstico: mostra qual campo do portão de reconstrução reprova
    inline void dump_teleport_ready( void* trailer )
    {
        __try
        {
            void* chassis = prism::offsets::field< void* >( trailer, 0x200 );
            void* root = prism::offsets::field< void* >( trailer, 0x30 );
            void* second = prism::offsets::field< void* >( trailer, 0x478 );
            CCore::g_instance->dlog( settings::logcat::teleport,
                "  ready-dump {:p}: chassis={:p}(read={}) root={:p}(obj={}) second={:p}(obj={})",
                trailer, chassis, readable_ptr( chassis ), root, plausible_object( root ),
                second, second == nullptr ? true : plausible_object( second ) );
            const uint32_t lists[ 3 ][ 2 ] = { { 0x218, 0x220 }, { 0x530, 0x538 }, { 0x1020, 0x1028 } };
            for ( uint32_t k = 0; k < 3; ++k )
            {
                void** begin = prism::offsets::field< void** >( trailer, lists[ k ][ 0 ] );
                const uint64_t count = prism::offsets::field< uint64_t >( trailer, lists[ k ][ 1 ] );
                int bad = -1;
                if ( count > 0 && count <= 0x100 && begin != nullptr &&
                     readable_span( begin, count * sizeof( void* ) ) >= count * sizeof( void* ) )
                {
                    for ( uint64_t i = 0; i < count; ++i )
                    {
                        void* e = begin[ i ];
                        const bool ok = k == 0
                            ? ( readable_span( e, 0x68 ) >= 0x68 &&
                                plausible_object( *static_cast< void** >( e ) ) )
                            : k == 1
                                ? ( readable_ptr( e ) &&
                                    readable_span( static_cast< uint8_t* >( e ) + 0x30, 4 ) >= 4 )
                                : plausible_object( e );
                        if ( !ok ) { bad = static_cast< int >( i ); break; }
                    }
                }
                CCore::g_instance->dlog( settings::logcat::teleport,
                    "  list +0x{:X}: begin={:p} count={} bad_elem={}",
                    lists[ k ][ 0 ], static_cast< const void* >( begin ), count, bad );
            }
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
    }

    // 260 - teleporte por-carreta do plugin: escreve o transform pela vfunc+0x2A8
    // (a mesma chamada por-membro do teleporte do conjunto) depois que a carreta
    // foi reconstruída; o link slave fica escondido durante a escrita
    inline bool teleport_safe( void* trailer, void* xform )
    {
        if ( !is_trailer_obj( trailer ) || cargo_freeze() ||
             !plausible_vfunc( trailer, 0x2A8 / 8 ) ) return false;
        if ( !teleport_ready( trailer ) )
        {
            static tp_wait_ent tp_wait[ 4 ] = {};
            tp_wait_ent* slot = &tp_wait[ 0 ];
            for ( auto& w : tp_wait )
            {
                if ( w.t == trailer ) { slot = &w; break; }
                if ( w.ms < slot->ms ) slot = &w;
            }
            if ( slot->ms == 0 || GetTickCount64() - slot->ms > 5000 )
            {
                slot->t = trailer;
                slot->ms = GetTickCount64();
                CCore::g_instance->dlog( settings::logcat::teleport,
                    "trailer teleport deferred on {:p} - rebuild not finished", trailer );
                dump_teleport_ready( trailer );
            }
            return false;
        }
        bool ok = false;
        void* slave = nullptr;
        __try
        {
            slave = prism::offsets::field< void* >( trailer, prism::offsets::trailer_slave );
            prism::offsets::field< void* >( trailer, prism::offsets::trailer_slave ) = nullptr;
            vcall< teleport_write_fn >( trailer, 0x2A8 / 8, xform, static_cast< uint8_t >( 1 ) );
            ok = true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        __try
        {
            prism::offsets::field< void* >( trailer, prism::offsets::trailer_slave ) = slave;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        if ( ok ) return true;
        if ( tp_fault_trailer != trailer || tp_fault_ms == 0 || GetTickCount64() - tp_fault_ms > 5000 )
        {
            tp_fault_trailer = trailer;
            tp_fault_ms = GetTickCount64();
            CCore::g_instance->warning( "trailer teleport faulted on {:p} - skipped", trailer );
        }
        return false;
    }

    // 054 - transform do cavalo
    inline bool truck_xform( void* game_actor, uint8_t* out32 )
    {
        void* truck = game_actor != nullptr
            ? prism::offsets::field< void* >( game_actor, prism::offsets::game_actor_truck ) : nullptr;
        if ( truck == nullptr ) return false;
        return vcall< prism::vehicle_get_transform_fn >( truck, 0xF8 / 8, out32 ) != nullptr;
    }

    inline bool detached_idx[ max_trailers ] = {};
    inline hook_xform_t parked_xform[ max_trailers ] = {};
    inline bool parked_xform_valid[ max_trailers ] = {};
    struct ghost_watch_t
    {
        void* inner = nullptr;
        uint64_t ms = 0;
        int slot = -1;
        float pos4[ 4 ] = {};
    };
    inline ghost_watch_t ghost_watch[ 16 ] = {};

    // elo de claim cortado no engate: dono/alvo + posicoes - o obstaculo
    // ressuscitado e reposicionado na traseira do dono (lado do alvo)
    struct claim_cut_t
    {
        void* owner = nullptr;
        void* target = nullptr;
        void* el = nullptr;
        void* container = nullptr;
        bool in_list = false;
        bool lost_logged = false;
        float ox = 0.f, oz = 0.f, tx = 0.f, tz = 0.f;
    };
    inline claim_cut_t claim_cuts[ 16 ] = {};
    inline int claim_cuts_n = 0;

    // sonda do corpo físico: pos(+0xA0) e vel(+0xD0) do corpo interno
    inline bool phys_probe( void* trailer, float pos4[ 4 ], float vel4[ 4 ], void** innerp )
    {
        bool ok = false;
        __try
        {
            void* phys = prism::offsets::field< void* >( trailer, 0x30 );
            void* inner = readable_ptr( phys )
                ? prism::offsets::field< void* >( phys, 0xf8 ) : nullptr;
            if ( !readable_ptr( inner ) ) return false;
            const float* p = reinterpret_cast< const float* >(
                static_cast< const uint8_t* >( inner ) + 0xa0 );
            const float* v = reinterpret_cast< const float* >(
                static_cast< const uint8_t* >( inner ) + 0xd0 );
            for ( int k = 0; k < 4; ++k ) { pos4[ k ] = p[ k ]; vel4[ k ] = v[ k ]; }
            if ( innerp != nullptr ) *innerp = inner;
            ok = true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return ok;
    }

    // prega o corpo no lugar: regrava a posicao capturada e zera a velocidade
    inline bool phys_pin( void* trailer, const float pos4[ 4 ] )
    {
        bool ok = false;
        __try
        {
            void* phys = prism::offsets::field< void* >( trailer, 0x30 );
            void* inner = readable_ptr( phys )
                ? prism::offsets::field< void* >( phys, 0xf8 ) : nullptr;
            if ( !readable_ptr( inner ) ) return false;
            float* p = reinterpret_cast< float* >(
                static_cast< uint8_t* >( inner ) + 0xa0 );
            float* v = reinterpret_cast< float* >(
                static_cast< uint8_t* >( inner ) + 0xd0 );
            for ( int k = 0; k < 4; ++k ) { p[ k ] = pos4[ k ]; v[ k ] = 0.f; }
            ok = true;
        }
        __except ( EXCEPTION_EXECUTE_HANDLER ) {}
        return ok;
    }

    inline int watch_frames[ max_trailers ] = {};
    inline float watch_pin[ max_trailers ][ 4 ] = {};
    inline bool watch_pin_valid[ max_trailers ] = {};

    // base nativa e ultimo valor escrito no empurro de massa (+0x4B8) por slot
    inline float weight_native[ max_trailers ] = {};
    inline float weight_written[ max_trailers ] = {};
    // idem para a massa efetiva propria (chassis+0x18C); o ultimo par e do cavalo
    inline float weight18_native[ max_trailers ] = {};
    inline float weight18_written[ max_trailers ] = {};
    inline float truck_weight_written = 0.f;
    inline int truck_weight_axles = 0;
    // base nativa e ultimo valor escrito da aderencia (wheelset+0x2A8); ultimo par e do cavalo
    inline float grip_native[ max_trailers ] = {};
    inline float grip_written[ max_trailers ] = {};
    inline float truck_grip_native = 0.f;
    inline float truck_grip_written = 0.f;
    // massa de carga do frete atual, publicada pelo evento de configuracao "job"
    inline std::atomic< float > job_cargo_kg{ 0.f };
    // ultimo total de carga lido das unidades (alimenta o peso dividido)
    inline float last_cargo_total_kg = -1.f;

    inline uint32_t rejoined_frames[ max_trailers ] = {};

    inline uint64_t carry_arm_tick = 0;
    inline bool carry_hold[ max_trailers ] = {};

    // fotografia do descarregamento: por slot, a pose, a juncao, o pai e as
    // marcas - tirada no bloqueio do teleporte, consumida pela restauracao
    struct cargo_slot_snap_t
    {
        bool valid = false;
        bool jointed = false;
        bool parent_is_truck = false;
        int parent_slot = -1;
        bool detached_mark = false;
        bool plugin_detached_mark = false;
        bool detached_slot_mark = false;
        hook_xform_t xform{};
    };
    inline cargo_slot_snap_t cargo_slot_snapshot[ max_trailers ] = {};
    inline uint32_t cargo_slot_snapshot_count = 0;

    // janela do carry: 2 minutos - o descarregamento lento pode demorar a
    // recriar as carretas; dentro dela as marcas carregadas sao estado salvo
    inline bool carry_window_active()
    {
        return carry_arm_tick != 0 && GetTickCount64() - carry_arm_tick < 120000;
    }

    inline bool own_head[ max_trailers ] = {};
    inline uint32_t carry_brake_frames = 0;
    inline uint32_t carry_frames = 0;

    inline int carry_park[ max_trailers ] = {};

    inline std::atomic< bool > parking_brake_on{ false };
    inline std::atomic< bool > parking_brake_known{ false };
    inline std::atomic< float > truck_speed_mps{ 0.f };
    inline std::atomic< bool > truck_speed_known{ false };
    // trava de desengate: so com o veiculo parado (velocidade ~0 m/s);
    // sem telemetria de velocidade, libera (fail-open)
    inline bool truck_stopped()
    {
        if ( !truck_speed_known.load( std::memory_order_relaxed ) ) return true;
        const float s = truck_speed_mps.load( std::memory_order_relaxed );
        return s > -0.05f && s < 0.05f;
    }
    inline uint64_t cargo_seq_ms = 0;
    inline bool cargo_respawn_done = false;

    inline uint64_t actor_tp_ms = 0;
    // 055 - relógio em milissegundos
    inline uint64_t steady_ms()
    {
        return static_cast< uint64_t >( std::chrono::duration_cast< std::chrono::milliseconds >(
            std::chrono::steady_clock::now().time_since_epoch() ).count() );
    }

    // 056 - janela de carga/descarga (20s após teleporte)
    inline bool in_cargo_window()
    {
        return cargo_seq_ms != 0 && steady_ms() - cargo_seq_ms < 20000;
    }
    // 272 - congela escritas do plugin enquanto o jogo refaz as carretas na carga
    inline bool cargo_freeze()
    {
        return in_cargo_window() && !cargo_respawn_done;
    }
    // 057 - regra do engate: freio de mão puxado (desativada - sempre libera)
    inline bool handbrake_ok( const bool cargo_exempt = true )
    {
        (void)cargo_exempt;
        return true;
    }

    inline void* chase_camera = nullptr;

    float hook_gap( void* trailer, void* parent, bool parent_is_truck );
    bool hook_far( void* trailer, void* parent, bool parent_is_truck );

    inline bool held[ settings::action_count ] = {};

    // 058 - o jogo está em primeiro plano
    inline bool game_has_focus()
    {
        DWORD pid = 0;
        GetWindowThreadProcessId( GetForegroundWindow(), &pid );
        return pid == GetCurrentProcessId();
    }

    // 059 - a tecla configurada está pressionada
    inline bool key_down( const settings::Action action, bool* first_press = nullptr )
    {
        const UINT packed = settings::key( action );
        bool down = false;
        if ( packed != 0 )
        {
            if ( packed & settings::KEY_JOYSTICK )
            {
                down = settings::joystick_button_down( packed );
            }
            else
            {
                down = ( GetAsyncKeyState( static_cast< int >( packed & settings::KEY_CODE_MASK ) ) & 0x8000 ) != 0;
                if ( down )
                {
                    if ( ( packed & settings::KEY_MOD_CTRL )  && !( GetAsyncKeyState( VK_CONTROL ) & 0x8000 ) ) down = false;
                    if ( ( packed & settings::KEY_MOD_SHIFT ) && !( GetAsyncKeyState( VK_SHIFT )   & 0x8000 ) ) down = false;
                    if ( ( packed & settings::KEY_MOD_ALT )   && !( GetAsyncKeyState( VK_MENU )    & 0x8000 ) ) down = false;
                }
            }
        }
        bool& was = held[ static_cast< int >( action ) ];
        if ( first_press != nullptr ) *first_press = down && !was;
        was = down;
        return down;
    }

    namespace ui
    {

        // 060 - cor hex linearizada pra UI
        inline ImVec4 pdv( const uint32_t hex )
        {
            const auto lin = []( const uint32_t c )
            {
                return std::pow( ( c & 0xFF ) / 255.f, 2.2f );
            };
            return ImVec4( lin( hex >> 16 ), lin( hex >> 8 ), lin( hex ), 1.f );
        }

        // 061 - cor hex convertida pra ImU32
        inline ImU32 pdv32( const uint32_t hex )
        {
            const auto lin = []( const uint32_t c )
            {
                return static_cast< int >( std::pow( ( c & 0xFF ) / 255.f, 2.2f ) * 255.f + 0.5f );
            };
            return IM_COL32( lin( hex >> 16 ), lin( hex >> 8 ), lin( hex ), 255 );
        }

        // 062 - botão liga/desliga da UI
        inline bool toggle_switch( const char* id, bool* v )
        {
            const float h = ImGui::GetFrameHeight();
            const float w = h * 1.9f;
            ImGui::InvisibleButton( id, ImVec2( w, h ) );
            const bool changed = ImGui::IsItemClicked();
            if ( changed ) *v = !*v;
            auto* dl = ImGui::GetWindowDrawList();
            const ImVec2 p = ImGui::GetItemRectMin();
            const float r = h * 0.5f;
            const ImU32 bg = *v ? pdv32( 0x27AE60 ) : pdv32( 0x656565 );
            dl->AddRectFilled( p, ImVec2( p.x + w, p.y + h ), bg, r );
            const float kx = *v ? p.x + w - r : p.x + r;
            dl->AddCircleFilled( ImVec2( kx, p.y + r ), r - 3.5f, pdv32( 0xF5F5F5 ) );
            return changed;
        }

        // 063 - alinha o próximo widget à direita
        inline void right_side( const float width )
        {
            ImGui::SameLine( 0.f, 0.f );
            ImGui::SetCursorPosX( ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width );
        }

        // 064 - texto cinza com quebra de linha
        inline void text_disabled_wrapped( const char* text )
        {
            ImGui::PushStyleColor( ImGuiCol_Text,
                ImGui::GetStyleColorVec4( ImGuiCol_TextDisabled ) );
            ImGui::TextWrapped( "%s", text );
            ImGui::PopStyleColor();
        }
    }

    // declarações das funções que vivem nos outros arquivos
    void lift_register_channels();
    void lift_axles_update( void* game_actor );
    void suspension_update();
    void release_all_axles();
    void brake_register_hooks();
    void brake_boost_update();
    void parking_hold_update();
    void steering_install();
    void steering_reset();
    void air_register_channels();
    void update_air( float dt );
    bool coupling_install();
    void coupling_register_channels();
    void weight_register_events();
    void coupling_parked_update();
    void render_cargo_restore_option();
    bool block_camera_zero_teleport( void* arg );
    void workshop_respawn_update();
    void workshop_respawn_discard();
    bool snapshot_cargo_graph();
    bool restore_cargo_detached();
    bool load_game_active();
    void load_game_update();
    void garage_update();
    extern void* attach_target;
    extern void* canon[ max_trailers ];
    int canon_index_of( const void* t );
    void trailer_weight_to_native( void* t );
    void release_detach_marks( void* t );
    void* canon_coupled_predecessor( void* t);
    bool trailer_is_live( const void* t );
    void light_watch_tick();

    // 236 - tabela global função↔número (registro estático por arquivo)
    struct fn_index_entry { uintptr_t addr; uint16_t num; const char* name; };
    inline std::vector< fn_index_entry >& fn_index_table()
    {
        static std::vector< fn_index_entry > v;
        return v;
    }

    // 237 - endereço de qualquer função (livre ou membro)
    template< typename F >
    inline uintptr_t fn_addr_of( F f )
    {
        uintptr_t v = 0;
        static_assert( sizeof( v ) >= sizeof( f ) );
        std::memcpy( &v, &f, sizeof( f ) );
        return v;
    }

    // 238 - registra uma função no índice
    inline void fn_index_add( const uintptr_t a, const uint16_t n, const char* s )
    {
        fn_index_table().push_back( { a, n, s } );
    }

    // 239 - RIP -> função registrada mais próxima
    inline const fn_index_entry* fn_index_lookup( const uint64_t rip )
    {
        const fn_index_entry* best = nullptr;
        for ( const auto& e : fn_index_table() )
        {
            if ( e.addr <= rip && ( best == nullptr || e.addr > best->addr ) )
            {
                best = &e;
            }
        }
        return best != nullptr && rip - best->addr < 0x10000 ? best : nullptr;
    }
}
