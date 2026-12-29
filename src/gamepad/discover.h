#pragma once

/* SDL returns an owned list of uint32_t identifiers. Keep that pointer and
   its matching allocator inside one call, outside the polling path. */
static uint32_t rype_gamepad_id(uint32_t index) {
    typedef uint32_t *(*List)(int *);
    typedef void (*Release)(void *);
    static RImport list_slot = {0}, release_slot = {0};
    List list = (List)r_import(&list_slot, "SDL3", "SDL_GetGamepads");
    Release release = (Release)r_import(&release_slot, "SDL3", "SDL_free");
    if (!list || !release) return 0;

    int count = 0;
    uint32_t *ids = list(&count);
    if (!ids) return 0;
    uint32_t id = count > 0 && index < (uint32_t)count ? ids[index] : 0;
    release(ids);
    return id;
}
