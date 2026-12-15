#pragma once
#include <atomic>
#include <dinput.h>
#include <memory>

#include "scssdk_telemetry.h"
#include "fmt/core.h"

#include "graphics/dx11_hook.hpp"
#include "input/di8_hook.hpp"
#include "managers/hooks_manager.hpp"
#include "settings/settings.hpp"

namespace br_carretas
{
    // sidecar file logger - the game's own log callback crashed the plugin,
    // so diagnostics go to Documents\Euro Truck Simulator 2\br_carretas_debug.log
    void diag_log( const std::string& msg );

    class CWindowManager;
    class CTrailerManipulation;

    namespace prism
    {
        class base_ctrl_u;
        class game_actor_u;
    };

    class CCore
    {
    private:
        const scs_telemetry_init_params_v101_t* init_params_;
        scs_log_t scs_log_;

        CDirectX11Hook* dx11_hook = nullptr;
        CDirectInput8Hook* di8_hook = nullptr;

        CWindowManager* window_manager_;
        CHooksManager* hooks_manager_;

        float last_mouse_pos_x_ = 500;
        float last_mouse_pos_y_ = 500;

        uint64_t base_ctrl_instance_ptr_address = 0;
        bool base_ctrl_scan_failed_ = false; // looked up every frame, so never rescan the exe after a miss
        std::shared_ptr< CTrailerManipulation > trailer_manipulation_ = nullptr;
        uint32_t game_actor_offset_in_base_ctrl = 0;

        bool truckersmp_ = false;

        void build_ui_frame_inner();

    public:
        static CCore* g_instance;

        bool disable_in_game_mouse = false;
        bool render_ui = false;
        std::atomic< int > in_game_wheel_delta{ 0 };

        int consume_in_game_wheel() { return this->in_game_wheel_delta.exchange( 0 ); }

        CCore( const scs_telemetry_init_params_v101_t* init_params );
        ~CCore();

        bool init();
        void destroy();

        void tick();
        void telemetry_config( const scs_telemetry_configuration_t* );

        bool on_mouse_input( LPDIDEVICEOBJECTDATA );
        bool render();
        void build_ui_frame();
        void toggle_input_hook();
        void toggle_ui();
        bool on_wnd_proc( HWND hwnd, UINT umsg, WPARAM wparam, LPARAM lparam );

        bool is_truckersmp() const
        {
            return this->truckersmp_;
        }

        CHooksManager* get_hooks_manager() const { return this->hooks_manager_; }

        prism::base_ctrl_u* get_base_ctrl_instance();
        prism::game_actor_u* get_game_actor();

        const scs_telemetry_init_params_v101_t* get_init_params() const { return this->init_params_; }

        // TODO: change to file only or something
        template < class... T >
        void debug( const char* fmt_s, T&&... args ) const
        {
#ifdef _DEBUG
            scs_log_( 0, fmt::vformat( std::string( "[br_carretas] " ) + fmt_s, fmt::make_format_args( args... ) ).c_str() );
#endif
        }

        // sidecar file logging - the game's log callback was crashing the plugin
        // gated on the Logs-tab switch: hooked paths run every frame, so
        // ungated logging is a per-frame disk-write storm (fprintf+fflush per
        // line) that tanks the FPS on slower machines. Off = not even the
        // format runs - the call costs a single flag check
        template < class... T >
        void info( const char* fmt_s, T&&... args ) const
        {
            if ( !settings::g_settings.debug_logs ) return;
            diag_log( "[br_carretas] " + fmt::vformat( fmt_s, fmt::make_format_args( args... ) ) );
        }

        template < class... T >
        void warning( const char* fmt_s, T&&... args ) const
        {
            if ( !settings::g_settings.debug_logs ) return;
            diag_log( "[br_carretas] WARNING " + fmt::vformat( fmt_s, fmt::make_format_args( args... ) ) );
        }

        template < class... T >
        void error( const char* fmt_s, T&&... args ) const
        {
            if ( !settings::g_settings.debug_logs ) return;
            diag_log( "[br_carretas] ERROR " + fmt::vformat( fmt_s, fmt::make_format_args( args... ) ) );
        }

        bool log_enabled( settings::logcat cat ) const
        {
            if ( !settings::g_settings.debug_logs ) return false;
            switch ( cat )
            {
            case settings::logcat::axles:    return settings::g_settings.log_axles;
            case settings::logcat::steering: return settings::g_settings.log_steering;
            case settings::logcat::truck:    return settings::g_settings.log_truck;
            case settings::logcat::coupling: return settings::g_settings.log_coupling;
            case settings::logcat::teleport: return settings::g_settings.log_teleport;
            case settings::logcat::cargo:    return settings::g_settings.log_cargo;
            }
            return false;
        }

        template < class... T >
        void dlog( settings::logcat cat, const char* fmt_s, T&&... args ) const
        {
            if ( !log_enabled( cat ) ) return;
            diag_log( "[br_carretas] " + fmt::vformat( fmt_s, fmt::make_format_args( args... ) ) );
        }
    };
}
