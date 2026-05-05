#pragma once

#include <d3d11.h>
#include <vector>

struct glow_vertex { float x, y; };

namespace glow_shader {

bool init(ID3D11Device* device, int width, int height);
void shutdown();
bool resize(int width, int height);

// silhouette_triangles: flat list, 3 vertices per triangle (screen pixel coords)
void render(ID3D11DeviceContext* ctx,
    const std::vector<glow_vertex>& silhouette_triangles,
    int width, int height,
    float glow_r, float glow_g, float glow_b, float glow_a,
    float blur_radius);

ID3D11ShaderResourceView* get_result_srv();

// Draw current result to given RTV (for accumulating multiple batches)
void draw_to_render_target(ID3D11DeviceContext* ctx,
    ID3D11RenderTargetView* rtv, int width, int height);

} // namespace glow_shader
