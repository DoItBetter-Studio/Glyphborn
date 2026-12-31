#include <stdio.h>
#include <time.h>

#include "platform/platform.h"
#include "render/render.h"
#include "input/input.h"
#include "game/game.h"
#include "audio/audio.h"
#include "achievements/achievements.h"
#include "scripting/xeno_runtime.h"
#include "discord/discord_ipc.h"

#define DISCORD_APP_ID "1581125052928106538"

#ifdef _WIN32
#include <windows.h>

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nShowCmd)
{
    if (AllocConsole()) {
        FILE* fDummy;
        freopen_s(&fDummy, "CONOUT$", "w", stdout);
        freopen_s(&fDummy, "CONOUT$", "w", stderr);
        setvbuf(stdout, NULL, _IONBF, 0);
        SetConsoleTitleA("Glyphborn Debug Console");
    }

    (void)hInstance;
    (void)hPrevInstance;
    (void)lpCmdLine;
    (void)nShowCmd;
#else
int main(void)
{
#endif
	discord_ipc_init(DISCORD_APP_ID);
	discord_ipc_register(DISCORD_APP_ID, "Glyphborn");

	discord_ipc_update_presence("In the main menu", "glyphborn", "Main Menu", (int64_t)time(NULL));

    // --- Rest of engine init ---
    PlatformWindowDesc window = {0};
    window.width  = FB_WIDTH;
    window.height = FB_HEIGHT;
    window.title  = "Glyphborn";

    platform_init(&window);
    platform_init_assets(1);

    if (!xeno_runtime_init()) {
	    platform_shutdown_assets(1);
	    platform_shutdown();
	    discord_ipc_shutdown();
	    return 1;
	}

    render_init(platform_get_native_window());
    audio_init();
    input_init(platform_get_native_window());
    game_init();

    float true_fps_accumulator = 0.0f;
    int32_t true_frame_counter = 0;
    char title_buffer[128];

    while (platform_running()) {
        platform_poll_events();

        render_begin_frame();
        render_clear(framebuffer_ui, 0x00000000);

        float delta_time = platform_frame_timing();

        true_frame_counter++;
        true_fps_accumulator += delta_time;

        if (true_fps_accumulator >= 1.0f) {
            snprintf(title_buffer, sizeof(title_buffer),
                     "Glyphborn | FPS: %d (%.2f ms)",
                     true_frame_counter, (1000.0f / (float)true_frame_counter));
            platform_set_window_title(title_buffer);

            true_frame_counter = 0;
            true_fps_accumulator -= 1.0f;
        }

		discord_ipc_update();

		DiscordEvent ev;
		while (discord_ipc_poll(&ev)) {
		    switch (ev.type) {
		    case DISCORD_EVENT_JOIN:         /* parse ev.text, then connect */ break;
		    case DISCORD_EVENT_JOIN_REQUEST: /* show a prompt, then discord_ipc_reply(ev.user_id, yes) */ break;
		    case DISCORD_EVENT_ERROR:        fprintf(stderr, "[Discord] %s\n", ev.text); break;
		    default: break;
		    }
		}

        game_update(delta_time);
        audio_update();

        game_render();
        game_render_ui();
        render_blend_ui_over_game();
        render_present();
    }

	discord_ipc_clear_presence();
	discord_ipc_shutdown();
    audio_shutdown();
    game_shutdown();
    xeno_runtime_shutdown();
    render_shutdown();
    platform_shutdown_assets(1);
    platform_shutdown();
    return 0;
}