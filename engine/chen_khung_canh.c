#include "chen_khung.h"

// Chỉ nhận cảnh trước HUD và lớp phủ độc lập, màu nhân sẵn alpha.
// hud cũng đúng khi đã xác nhận cảnh không có lớp phủ.
FluidReason fluid_scene(const FluidFrame *f) {
    if (!f->surface) return FM_SURFACE;
    if (f->mode != 2) return FM_OFF;
    if (f->cut || f->video || f->fov_jump) return FM_CUT;
    if (!f->scene || !f->depth || !f->matrix) return FM_DATA;
    if (!f->hud) return FM_HUD;
    if (!f->shaders) return FM_SHADER;
    return FM_OK;
}
