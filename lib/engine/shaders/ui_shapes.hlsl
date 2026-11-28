// The UI's shapes, one instance each, every edge found from a distance so it stays smooth at any
// size, turn or tilt, shaded by its built in material.

#include "ui_materials.hlsli"

float4 shape_ps(ShapeOut i) : SV_Target0
{
    UiPixel q = ui_shape(i);
    return ui_finish(q, ui_apply_material(q));
}
