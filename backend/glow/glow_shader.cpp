#include "glow_shader.h"
#include <d3dcompiler.h>
#include <cmath>
#include <algorithm>
#include <cstring>

#pragma comment(lib, "d3dcompiler.lib")

namespace glow_shader {

struct cb_silhouette {
    float width, height, _0, _1;
};

struct cb_blur {
    float dir_x, dir_y, radius, _0;
};

struct cb_composite {
    float r, g, b, a;
};

static ID3D11Device* s_device = nullptr;
static ID3D11VertexShader* s_vs_silhouette = nullptr;
static ID3D11PixelShader* s_ps_silhouette = nullptr;
static ID3D11VertexShader* s_vs_fullscreen = nullptr;
static ID3D11PixelShader* s_ps_blur = nullptr;
static ID3D11PixelShader* s_ps_composite = nullptr;
static ID3D11PixelShader* s_ps_copy = nullptr;
static ID3D11InputLayout* s_layout_silhouette = nullptr;
static ID3D11InputLayout* s_layout_fullscreen = nullptr;
static ID3D11Buffer* s_cb_silhouette = nullptr;
static ID3D11Buffer* s_cb_blur = nullptr;
static ID3D11Buffer* s_cb_composite = nullptr;
static ID3D11Buffer* s_vb_fullscreen = nullptr;
static ID3D11Buffer* s_vb_triangles = nullptr;
static ID3D11SamplerState* s_sampler = nullptr;
static ID3D11BlendState* s_blend_silhouette = nullptr;
static ID3D11BlendState* s_blend_composite = nullptr;
static ID3D11RasterizerState* s_rasterizer = nullptr;
static ID3D11DepthStencilState* s_depth_off = nullptr;

static ID3D11Texture2D* s_rt_silhouette = nullptr;
static ID3D11RenderTargetView* s_rtv_silhouette = nullptr;
static ID3D11ShaderResourceView* s_srv_silhouette = nullptr;
static ID3D11Texture2D* s_rt_temp = nullptr;
static ID3D11RenderTargetView* s_rtv_temp = nullptr;
static ID3D11ShaderResourceView* s_srv_temp = nullptr;
static ID3D11Texture2D* s_rt_blur = nullptr;
static ID3D11RenderTargetView* s_rtv_blur = nullptr;
static ID3D11ShaderResourceView* s_srv_blur = nullptr;
static ID3D11Texture2D* s_rt_composite = nullptr;
static ID3D11RenderTargetView* s_rtv_composite = nullptr;
static ID3D11ShaderResourceView* s_srv_composite = nullptr;

static int s_width = 0, s_height = 0;

static const char* vs_silhouette_src = R"(
cbuffer cb : register(b0) { float2 size; float2 _pad; }
struct VOut {
    float4 pos : SV_Position;
};
VOut main(float2 pos : POSITION) {
    VOut o;
    float2 ndc = float2(pos.x / size.x * 2 - 1, 1 - pos.y / size.y * 2);
    o.pos = float4(ndc, 0, 1);
    return o;
}
)";

static const char* ps_silhouette_src = R"(
float4 main() : SV_Target {
    return float4(1, 1, 1, 1);
}
)";

static const char* vs_fullscreen_src = R"(
struct VOut {
    float4 pos : SV_Position;
    float2 uv : TEXCOORD0;
};
VOut main(uint id : SV_VertexID) {
    float2 uv = float2(id & 1, id >> 1);
    VOut o;
    o.pos = float4(uv * 2 - 1, 0, 1);
    o.pos.y = -o.pos.y;
    o.uv = uv;
    return o;
}
)";

static const char* ps_blur_src = R"(
Texture2D tex : register(t0);
SamplerState samp : register(s0);
cbuffer cb : register(b0) {
    float2 dir;
    float radius;
    float _pad;
}
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float sigma = max(radius * 0.5, 0.5);
    int samples = 1 + 2 * min((int)radius, 7);
    int half_samp = samples / 2;
    float4 acc = 0;
    float sum = 0;
    for (int i = -half_samp; i <= half_samp; i++) {
        float t = (float)i / (float)(half_samp > 0 ? half_samp : 1);
        float w = exp(-t * t / (2 * sigma * sigma));
        acc += tex.Sample(samp, uv + dir * (float)i) * w;
        sum += w;
    }
    return acc / sum;
}
)";

static const char* ps_copy_src = R"(
Texture2D tex : register(t0);
SamplerState samp : register(s0);
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    return tex.Sample(samp, uv);
}
)";

static const char* ps_composite_src = R"(
Texture2D tex_blur : register(t0);
Texture2D tex_silhouette : register(t1);
SamplerState samp : register(s0);
cbuffer cb : register(b0) {
    float4 glow_color;
}
float4 main(float4 pos : SV_Position, float2 uv : TEXCOORD0) : SV_Target {
    float blur_a = tex_blur.Sample(samp, uv).a;
    float sil_a = tex_silhouette.Sample(samp, uv).a;
    float glow = max(0, blur_a - sil_a);
    return float4(glow_color.rgb, glow * glow_color.a);
}
)";

static bool compile_shader(ID3D11Device* dev, const char* src, const char* entry, const char* target,
    ID3DBlob** blob) {
    ID3DBlob* err = nullptr;
    HRESULT hr = D3DCompile(src, (SIZE_T)strlen(src), nullptr, nullptr, nullptr, entry, target,
        D3DCOMPILE_OPTIMIZATION_LEVEL1, 0, blob, &err);
    if (FAILED(hr)) {
        if (err) { err->Release(); }
        return false;
    }
    if (err) err->Release();
    return true;
}

bool init(ID3D11Device* device, int width, int height) {
    s_device = device;
    s_width = width;
    s_height = height;

    ID3DBlob* blob = nullptr;
    if (!compile_shader(device, vs_silhouette_src, "main", "vs_4_0", &blob)) return false;
    device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &s_vs_silhouette);
    D3D11_INPUT_ELEMENT_DESC layout_sil[] = {
        { "POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0 }
    };
    device->CreateInputLayout(layout_sil, 1, blob->GetBufferPointer(), blob->GetBufferSize(), &s_layout_silhouette);
    blob->Release();

    if (!compile_shader(device, ps_silhouette_src, "main", "ps_4_0", &blob)) return false;
    device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &s_ps_silhouette);
    blob->Release();

    if (!compile_shader(device, vs_fullscreen_src, "main", "vs_4_0", &blob)) return false;
    device->CreateVertexShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &s_vs_fullscreen);
    device->CreateInputLayout(nullptr, 0, nullptr, 0, &s_layout_fullscreen);
    blob->Release();

    if (!compile_shader(device, ps_blur_src, "main", "ps_4_0", &blob)) return false;
    device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &s_ps_blur);
    blob->Release();

    if (!compile_shader(device, ps_composite_src, "main", "ps_4_0", &blob)) return false;
    device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &s_ps_composite);
    blob->Release();

    if (!compile_shader(device, ps_copy_src, "main", "ps_4_0", &blob)) return false;
    device->CreatePixelShader(blob->GetBufferPointer(), blob->GetBufferSize(), nullptr, &s_ps_copy);
    blob->Release();

    D3D11_BUFFER_DESC cbd = {};
    cbd.ByteWidth = 16;
    cbd.Usage = D3D11_USAGE_DYNAMIC;
    cbd.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    cbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    device->CreateBuffer(&cbd, nullptr, &s_cb_silhouette);
    device->CreateBuffer(&cbd, nullptr, &s_cb_blur);
    cbd.ByteWidth = 16;
    device->CreateBuffer(&cbd, nullptr, &s_cb_composite);

    float quad[] = { 0, 0, 1, 0, 0, 1, 1, 1 };
    D3D11_BUFFER_DESC vbd = {};
    vbd.ByteWidth = sizeof(quad);
    vbd.Usage = D3D11_USAGE_IMMUTABLE;
    vbd.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA init = { quad };
    device->CreateBuffer(&vbd, &init, &s_vb_fullscreen);

    vbd.Usage = D3D11_USAGE_DYNAMIC;
    vbd.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    vbd.ByteWidth = 65536;
    device->CreateBuffer(&vbd, nullptr, &s_vb_triangles);

    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    device->CreateSamplerState(&sd, &s_sampler);

    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].BlendEnable = TRUE;
    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ZERO;
    bd.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    device->CreateBlendState(&bd, &s_blend_silhouette);

    bd.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bd.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bd.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bd.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
    bd.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
    device->CreateBlendState(&bd, &s_blend_composite);

    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.ScissorEnable = FALSE;
    device->CreateRasterizerState(&rd, &s_rasterizer);

    D3D11_DEPTH_STENCIL_DESC dsd = {};
    dsd.DepthEnable = FALSE;
    device->CreateDepthStencilState(&dsd, &s_depth_off);

    return resize(width, height);
}

void shutdown() {
    if (s_layout_silhouette) { s_layout_silhouette->Release(); s_layout_silhouette = nullptr; }
    if (s_layout_fullscreen) { s_layout_fullscreen->Release(); s_layout_fullscreen = nullptr; }
    if (s_vs_silhouette) { s_vs_silhouette->Release(); s_vs_silhouette = nullptr; }
    if (s_ps_silhouette) { s_ps_silhouette->Release(); s_ps_silhouette = nullptr; }
    if (s_vs_fullscreen) { s_vs_fullscreen->Release(); s_vs_fullscreen = nullptr; }
    if (s_ps_blur) { s_ps_blur->Release(); s_ps_blur = nullptr; }
    if (s_ps_composite) { s_ps_composite->Release(); s_ps_composite = nullptr; }
    if (s_ps_copy) { s_ps_copy->Release(); s_ps_copy = nullptr; }
    if (s_cb_silhouette) { s_cb_silhouette->Release(); s_cb_silhouette = nullptr; }
    if (s_cb_blur) { s_cb_blur->Release(); s_cb_blur = nullptr; }
    if (s_cb_composite) { s_cb_composite->Release(); s_cb_composite = nullptr; }
    if (s_vb_fullscreen) { s_vb_fullscreen->Release(); s_vb_fullscreen = nullptr; }
    if (s_vb_triangles) { s_vb_triangles->Release(); s_vb_triangles = nullptr; }
    if (s_sampler) { s_sampler->Release(); s_sampler = nullptr; }
    if (s_blend_silhouette) { s_blend_silhouette->Release(); s_blend_silhouette = nullptr; }
    if (s_blend_composite) { s_blend_composite->Release(); s_blend_composite = nullptr; }
    if (s_rasterizer) { s_rasterizer->Release(); s_rasterizer = nullptr; }
    if (s_depth_off) { s_depth_off->Release(); s_depth_off = nullptr; }
    if (s_rtv_silhouette) { s_rtv_silhouette->Release(); s_rtv_silhouette = nullptr; }
    if (s_srv_silhouette) { s_srv_silhouette->Release(); s_srv_silhouette = nullptr; }
    if (s_rt_silhouette) { s_rt_silhouette->Release(); s_rt_silhouette = nullptr; }
    if (s_rtv_temp) { s_rtv_temp->Release(); s_rtv_temp = nullptr; }
    if (s_srv_temp) { s_srv_temp->Release(); s_srv_temp = nullptr; }
    if (s_rt_temp) { s_rt_temp->Release(); s_rt_temp = nullptr; }
    if (s_rtv_blur) { s_rtv_blur->Release(); s_rtv_blur = nullptr; }
    if (s_srv_blur) { s_srv_blur->Release(); s_srv_blur = nullptr; }
    if (s_rt_blur) { s_rt_blur->Release(); s_rt_blur = nullptr; }
    if (s_rtv_composite) { s_rtv_composite->Release(); s_rtv_composite = nullptr; }
    if (s_srv_composite) { s_srv_composite->Release(); s_srv_composite = nullptr; }
    if (s_rt_composite) { s_rt_composite->Release(); s_rt_composite = nullptr; }
    s_device = nullptr;
}

static void release_rt() {
    if (s_rtv_silhouette) { s_rtv_silhouette->Release(); s_rtv_silhouette = nullptr; }
    if (s_srv_silhouette) { s_srv_silhouette->Release(); s_srv_silhouette = nullptr; }
    if (s_rt_silhouette) { s_rt_silhouette->Release(); s_rt_silhouette = nullptr; }
    if (s_rtv_temp) { s_rtv_temp->Release(); s_rtv_temp = nullptr; }
    if (s_srv_temp) { s_srv_temp->Release(); s_srv_temp = nullptr; }
    if (s_rt_temp) { s_rt_temp->Release(); s_rt_temp = nullptr; }
    if (s_rtv_blur) { s_rtv_blur->Release(); s_rtv_blur = nullptr; }
    if (s_srv_blur) { s_srv_blur->Release(); s_srv_blur = nullptr; }
    if (s_rt_blur) { s_rt_blur->Release(); s_rt_blur = nullptr; }
    if (s_rtv_composite) { s_rtv_composite->Release(); s_rtv_composite = nullptr; }
    if (s_srv_composite) { s_srv_composite->Release(); s_srv_composite = nullptr; }
    if (s_rt_composite) { s_rt_composite->Release(); s_rt_composite = nullptr; }
}

bool resize(int width, int height) {
    if (width <= 0 || height <= 0) return false;
    s_width = width;
    s_height = height;
    release_rt();

    D3D11_TEXTURE2D_DESC td = {};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

    if (FAILED(s_device->CreateTexture2D(&td, nullptr, &s_rt_silhouette))) return false;
    s_device->CreateRenderTargetView(s_rt_silhouette, nullptr, &s_rtv_silhouette);
    s_device->CreateShaderResourceView(s_rt_silhouette, nullptr, &s_srv_silhouette);

    if (FAILED(s_device->CreateTexture2D(&td, nullptr, &s_rt_temp))) return false;
    s_device->CreateRenderTargetView(s_rt_temp, nullptr, &s_rtv_temp);
    s_device->CreateShaderResourceView(s_rt_temp, nullptr, &s_srv_temp);

    if (FAILED(s_device->CreateTexture2D(&td, nullptr, &s_rt_blur))) return false;
    s_device->CreateRenderTargetView(s_rt_blur, nullptr, &s_rtv_blur);
    s_device->CreateShaderResourceView(s_rt_blur, nullptr, &s_srv_blur);

    if (FAILED(s_device->CreateTexture2D(&td, nullptr, &s_rt_composite))) return false;
    s_device->CreateRenderTargetView(s_rt_composite, nullptr, &s_rtv_composite);
    s_device->CreateShaderResourceView(s_rt_composite, nullptr, &s_srv_composite);

    return true;
}

void render(ID3D11DeviceContext* ctx,
    const std::vector<glow_vertex>& silhouette_triangles,
    int width, int height,
    float glow_r, float glow_g, float glow_b, float glow_a,
    float blur_radius)
{
    if (!ctx || !s_vs_silhouette || silhouette_triangles.empty() || width <= 0 || height <= 0)
        return;

    if (width != s_width || height != s_height)
        resize(width, height);

    ID3D11RenderTargetView* orig_rtv = nullptr;
    ID3D11DepthStencilView* orig_dsv = nullptr;
    ctx->OMGetRenderTargets(1, &orig_rtv, &orig_dsv);

    const float clear_sil[4] = { 0, 0, 0, 0 };
    ctx->ClearRenderTargetView(s_rtv_silhouette, clear_sil);
    ctx->ClearRenderTargetView(s_rtv_temp, clear_sil);
    ctx->ClearRenderTargetView(s_rtv_blur, clear_sil);
    ctx->ClearRenderTargetView(s_rtv_composite, clear_sil);

    // Pass 1: Silhouette - white triangles
    ctx->OMSetRenderTargets(1, &s_rtv_silhouette, nullptr);
    ctx->OMSetBlendState(s_blend_silhouette, nullptr, 0xffffffff);
    ctx->OMSetDepthStencilState(s_depth_off, 0);
    ctx->RSSetState(s_rasterizer);

    D3D11_VIEWPORT vp = { 0, 0, (float)width, (float)height, 0, 1 };
    ctx->RSSetViewports(1, &vp);

    D3D11_MAPPED_SUBRESOURCE mapped;
    if (SUCCEEDED(ctx->Map(s_cb_silhouette, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        ((float*)mapped.pData)[0] = (float)width;
        ((float*)mapped.pData)[1] = (float)height;
        ctx->Unmap(s_cb_silhouette, 0);
    }
    ctx->VSSetShader(s_vs_silhouette, nullptr, 0);
    ctx->VSSetConstantBuffers(0, 1, &s_cb_silhouette);
    ctx->PSSetShader(s_ps_silhouette, nullptr, 0);

    size_t tri_count = silhouette_triangles.size() / 3;
    if (tri_count > 0) {
        size_t bytes = tri_count * 3 * sizeof(glow_vertex);
        if (bytes > 65536) bytes = 65536;
        if (SUCCEEDED(ctx->Map(s_vb_triangles, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
            memcpy(mapped.pData, silhouette_triangles.data(), bytes);
            ctx->Unmap(s_vb_triangles, 0);
        }
        UINT stride = sizeof(glow_vertex);
        UINT offset = 0;
        ctx->IASetInputLayout(s_layout_silhouette);
        ctx->IASetVertexBuffers(0, 1, &s_vb_triangles, &stride, &offset);
        ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        ctx->Draw((UINT)(tri_count * 3), 0);
    }

    // Pass 2 & 3: Gaussian blur (horizontal -> temp, vertical -> blur)
    UINT stride = 0, offset = 0;
    ctx->VSSetShader(s_vs_fullscreen, nullptr, 0);
    ctx->IASetInputLayout(s_layout_fullscreen);
    ctx->IASetVertexBuffers(0, 1, &s_vb_fullscreen, &stride, &offset);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);

    float radius = (std::max)(1.0f, (std::min)(blur_radius, 50.0f));

    // Horizontal blur: silhouette -> temp
    ctx->OMSetRenderTargets(1, &s_rtv_temp, nullptr);
    ctx->PSSetShader(s_ps_blur, nullptr, 0);
    ctx->PSSetShaderResources(0, 1, &s_srv_silhouette);
    ctx->PSSetSamplers(0, 1, &s_sampler);
    if (SUCCEEDED(ctx->Map(s_cb_blur, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        ((float*)mapped.pData)[0] = 1.0f / width;
        ((float*)mapped.pData)[1] = 0;
        ((float*)mapped.pData)[2] = radius;
        ctx->Unmap(s_cb_blur, 0);
    }
    ctx->PSSetConstantBuffers(0, 1, &s_cb_blur);
    ctx->Draw(4, 0);

    ID3D11ShaderResourceView* null_srv = nullptr;
    ctx->PSSetShaderResources(0, 1, &null_srv);

    // Vertical blur: temp -> blur
    ctx->OMSetRenderTargets(1, &s_rtv_blur, nullptr);
    ctx->PSSetShaderResources(0, 1, &s_srv_temp);
    if (SUCCEEDED(ctx->Map(s_cb_blur, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        ((float*)mapped.pData)[0] = 0;
        ((float*)mapped.pData)[1] = 1.0f / height;
        ((float*)mapped.pData)[2] = radius;
        ctx->Unmap(s_cb_blur, 0);
    }
    ctx->Draw(4, 0);
    ctx->PSSetShaderResources(0, 1, &null_srv);

    // Pass 4: Composite - blur - silhouette, tint, output to composite
    ctx->OMSetRenderTargets(1, &s_rtv_composite, nullptr);
    ctx->OMSetBlendState(s_blend_silhouette, nullptr, 0xffffffff);
    ctx->PSSetShader(s_ps_composite, nullptr, 0);
    ID3D11ShaderResourceView* srvs[2] = { s_srv_blur, s_srv_silhouette };
    ctx->PSSetShaderResources(0, 2, srvs);
    if (SUCCEEDED(ctx->Map(s_cb_composite, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) {
        ((float*)mapped.pData)[0] = glow_r;
        ((float*)mapped.pData)[1] = glow_g;
        ((float*)mapped.pData)[2] = glow_b;
        ((float*)mapped.pData)[3] = glow_a;
        ctx->Unmap(s_cb_composite, 0);
    }
    ctx->PSSetConstantBuffers(0, 1, &s_cb_composite);
    ctx->Draw(4, 0);

    ID3D11ShaderResourceView* null_srvs[2] = { nullptr, nullptr };
    ctx->PSSetShaderResources(0, 2, null_srvs);

    ctx->OMSetRenderTargets(1, &orig_rtv, orig_dsv);
    if (orig_rtv) orig_rtv->Release();
    if (orig_dsv) orig_dsv->Release();
}

ID3D11ShaderResourceView* get_result_srv() {
    return s_srv_composite;
}

void draw_to_render_target(ID3D11DeviceContext* ctx,
    ID3D11RenderTargetView* rtv, int width, int height)
{
    if (!ctx || !rtv || !s_ps_copy || !s_srv_composite || width <= 0 || height <= 0)
        return;

    ID3D11RenderTargetView* orig_rtv = nullptr;
    ID3D11DepthStencilView* orig_dsv = nullptr;
    ctx->OMGetRenderTargets(1, &orig_rtv, &orig_dsv);

    ctx->OMSetRenderTargets(1, &rtv, nullptr);
    ctx->OMSetBlendState(s_blend_composite, nullptr, 0xffffffff);
    ctx->OMSetDepthStencilState(s_depth_off, 0);
    ctx->RSSetState(s_rasterizer);

    D3D11_VIEWPORT vp = { 0, 0, (float)width, (float)height, 0, 1 };
    ctx->RSSetViewports(1, &vp);

    ctx->VSSetShader(s_vs_fullscreen, nullptr, 0);
    ctx->PSSetShader(s_ps_copy, nullptr, 0);
    ctx->PSSetShaderResources(0, 1, &s_srv_composite);
    ctx->PSSetSamplers(0, 1, &s_sampler);

    UINT stride = 8, offset = 0;
    ctx->IASetInputLayout(s_layout_fullscreen);
    ctx->IASetVertexBuffers(0, 1, &s_vb_fullscreen, &stride, &offset);
    ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLESTRIP);
    ctx->Draw(4, 0);

    ID3D11ShaderResourceView* null_srv = nullptr;
    ctx->PSSetShaderResources(0, 1, &null_srv);

    ctx->OMSetRenderTargets(1, &orig_rtv, orig_dsv);
    if (orig_rtv) orig_rtv->Release();
    if (orig_dsv) orig_dsv->Release();
}

} // namespace glow_shader
