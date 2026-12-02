// The UI's shapes, one instance each. Every edge is found from a distance, so it stays smooth at
// any size, turn or tilt, and each shape is shaded by its built-in material.

#include "ui_materials.hlsli"

// Returns the color of a shape's pixel, shaded by its material and finished by `ui_finish`.
float4 shape_ps(ShapeOut i) : SV_Target0
{
    UiPixel q = ui_shape(i);
    return ui_finish(q, ui_apply_material(q));
}
