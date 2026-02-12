#include "dwrite_text.h"

#include <d2d1.h>
#include <dwrite.h>
#include <dxgiformat.h>

#include <stdint.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#include <d2d1helper.h>

#ifndef D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT
#define D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT ((D2D1_DRAW_TEXT_OPTIONS)0x00000004)
#endif

static ID2D1Factory *g_d2d_factory;
static IDWriteFactory *g_dw_factory;
static ID2D1DCRenderTarget *g_dc_rt;
static ID2D1SolidColorBrush *g_brush;
static bool g_active;

static void SafeRelease(IUnknown **p)
{
    if (p && *p)
    {
        (*p)->Release();
        *p = nullptr;
    }
}

static bool EnsureFactories(void)
{
    if (!g_d2d_factory)
    {
        HRESULT hr = D2D1CreateFactory(
            D2D1_FACTORY_TYPE_SINGLE_THREADED,
            __uuidof(ID2D1Factory),
            nullptr,
            reinterpret_cast<void **>(&g_d2d_factory));
        if (FAILED(hr) || !g_d2d_factory) return false;
    }
    if (!g_dw_factory)
    {
        HRESULT hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&g_dw_factory));
        if (FAILED(hr) || !g_dw_factory) return false;
    }
    if (!g_dc_rt)
    {
        D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            0,
            0,
            D2D1_RENDER_TARGET_USAGE_GDI_COMPATIBLE,
            D2D1_FEATURE_LEVEL_DEFAULT);
        HRESULT hr = g_d2d_factory->CreateDCRenderTarget(&props, &g_dc_rt);
        if (FAILED(hr) || !g_dc_rt) return false;
    }
    return true;
}

bool DWriteText_Begin(HDC hdc, const RECT *bind_rc)
{
    if (!hdc || !bind_rc) return false;
    if (!EnsureFactories()) return false;

    HRESULT hr = g_dc_rt->BindDC(hdc, bind_rc);
    if (FAILED(hr)) return false;

    g_dc_rt->BeginDraw();
    g_active = true;
    return true;
}

void DWriteText_End(void)
{
    if (!g_active) return;
    HRESULT hr = g_dc_rt->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET)
    {
        SafeRelease(reinterpret_cast<IUnknown **>(&g_brush));
        SafeRelease(reinterpret_cast<IUnknown **>(&g_dc_rt));
        g_active = false;
        return;
    }
    g_active = false;
}

static IDWriteTextFormat *CreateFormat(int font_size)
{
    if (!g_dw_factory) return nullptr;
    FLOAT size = (font_size > 0) ? (FLOAT)font_size : 16.0f;

    IDWriteTextFormat *fmt = nullptr;
    HRESULT hr = g_dw_factory->CreateTextFormat(
        L"Segoe UI",
        nullptr,
        DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH_NORMAL,
        size,
        L"",
        &fmt);
    if (FAILED(hr)) return nullptr;

    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
    return fmt;
}

bool DWriteText_DrawText(const wchar_t *text, int text_len, const RECT *r, COLORREF color, int font_size)
{
    if (!g_active || !g_dc_rt || !text || text_len <= 0 || !r) return false;

    if (!g_brush)
    {
        HRESULT hr = g_dc_rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 1), &g_brush);
        if (FAILED(hr) || !g_brush) return false;
    }

    float rr = GetRValue(color) / 255.0f;
    float gg = GetGValue(color) / 255.0f;
    float bb = GetBValue(color) / 255.0f;
    g_brush->SetColor(D2D1::ColorF(rr, gg, bb, 1.0f));

    IDWriteTextFormat *fmt = CreateFormat(font_size);
    if (!fmt) return false;

    D2D1_RECT_F rf;
    rf.left = (FLOAT)r->left;
    rf.top = (FLOAT)r->top;
    rf.right = (FLOAT)r->right;
    rf.bottom = (FLOAT)r->bottom;

    g_dc_rt->DrawText(text, (UINT32)text_len, fmt, rf, g_brush, D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT, DWRITE_MEASURING_MODE_NATURAL);
    fmt->Release();
    return true;
}

bool DWriteText_MeasureText(const wchar_t *text, int text_len, int font_size, float *out_w, float *out_h)
{
    if (out_w) *out_w = 0;
    if (out_h) *out_h = 0;
    if (!text || text_len <= 0 || !out_w || !out_h) return false;
    if (!EnsureFactories()) return false;

    IDWriteTextFormat *fmt = CreateFormat(font_size);
    if (!fmt) return false;

    IDWriteTextLayout *layout = nullptr;
    HRESULT hr = g_dw_factory->CreateTextLayout(text, (UINT32)text_len, fmt, 1000000.0f, 1000000.0f, &layout);
    fmt->Release();
    if (FAILED(hr) || !layout) return false;

    DWRITE_TEXT_METRICS m;
    layout->GetMetrics(&m);
    layout->Release();

    *out_w = m.widthIncludingTrailingWhitespace;
    *out_h = m.height;
    return true;
}
