#include <stdlib.h>
#include <stdio.h>

#include <causality.h>

/** Open the Zist window and run Causality's event loop until it closes. */
int main(void)
{
    Ca_Instance *instance = ca_instance_create(&(Ca_InstanceDesc){
        .app_name = "Zist",
    });
    if (!instance) {
        fputs("zist: could not initialize Causality\n", stderr);
        return EXIT_FAILURE;
    }

    Ca_Window *window = ca_window_create(instance, &(Ca_WindowDesc){
        .title = "Zist",
        .width = 960,
        .height = 640,
        .native_frame = true,
        .resizable = true,
    });
    if (!window) {
        fputs("zist: could not open the window\n", stderr);
        ca_instance_destroy(instance);
        return EXIT_FAILURE;
    }

    while (ca_instance_tick(instance)) {
    }

    ca_instance_destroy(instance);
    return EXIT_SUCCESS;
}
