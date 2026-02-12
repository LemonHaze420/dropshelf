#define WIN32_LEAN_AND_MEAN
#include "icon_wic.h"

#include <wincodec.h>

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#ifndef SAFE_RELEASE
#define SAFE_RELEASE(p) do { if ((p) != NULL) { (p)->lpVtbl->Release((p)); (p) = NULL; } } while (0)
#endif

static HICON Icon__FromBGRA32(uint32_t *bgra, int w, int h)
{
    BITMAPV5HEADER bi = {0};
    bi.bV5Size = sizeof(bi);
    bi.bV5Width = w;
    bi.bV5Height = -h; // top-down
    bi.bV5Planes = 1;
    bi.bV5BitCount = 32;
    bi.bV5Compression = BI_BITFIELDS;
    bi.bV5RedMask = 0x00FF0000;
    bi.bV5GreenMask = 0x0000FF00;
    bi.bV5BlueMask = 0x000000FF;
    bi.bV5AlphaMask = 0xFF000000;

    void *dib_bits = NULL;
    HDC hdc = GetDC(NULL);
    HBITMAP color = CreateDIBSection(hdc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, &dib_bits, NULL, 0);
    ReleaseDC(NULL, hdc);
    if (!color || !dib_bits) return NULL;

    for (int i = 0; i < w * h; i++)
    {
        uint8_t *p = (uint8_t *)&bgra[i];
        uint32_t a = p[3];
        p[0] = (uint8_t)((p[0] * a) / 255);
        p[1] = (uint8_t)((p[1] * a) / 255);
        p[2] = (uint8_t)((p[2] * a) / 255);
    }

    memcpy(dib_bits, bgra, (size_t)w * (size_t)h * 4);

    int mask_stride = ((w + 31) / 32) * 4;
    size_t mask_bytes = (size_t)mask_stride * (size_t)h;
    void *mask_bits = calloc(1, mask_bytes);
    HBITMAP mask = CreateBitmap(w, h, 1, 1, mask_bits);
    free(mask_bits);

    ICONINFO ii = {0};
    ii.fIcon = TRUE;
    ii.hbmColor = color;
    ii.hbmMask = mask;

    HICON icon = CreateIconIndirect(&ii);

    DeleteObject(color);
    DeleteObject(mask);

    return icon;
}

HICON Icon_LoadPngAsHicon(const wchar_t *png_path, int size_px)
{
    if (!png_path || size_px <= 0) return NULL;

    HICON icon = NULL;

    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapScaler *scaler = NULL;
    IWICFormatConverter *converter = NULL;

    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
        &IID_IWICImagingFactory, (void **)&factory);
    if (FAILED(hr)) goto done;

    hr = factory->lpVtbl->CreateDecoderFromFilename(factory, png_path, NULL, GENERIC_READ,
        WICDecodeMetadataCacheOnLoad, &decoder);
    if (FAILED(hr)) goto done;

    hr = decoder->lpVtbl->GetFrame(decoder, 0, &frame);
    if (FAILED(hr)) goto done;

    hr = factory->lpVtbl->CreateBitmapScaler(factory, &scaler);
    if (FAILED(hr)) goto done;

    hr = scaler->lpVtbl->Initialize(scaler, (IWICBitmapSource *)frame, (UINT)size_px, (UINT)size_px,
        WICBitmapInterpolationModeFant);
    if (FAILED(hr)) goto done;

    hr = factory->lpVtbl->CreateFormatConverter(factory, &converter);
    if (FAILED(hr)) goto done;

    hr = converter->lpVtbl->Initialize(converter, (IWICBitmapSource *)scaler,
        &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL, 0.0,
        WICBitmapPaletteTypeCustom);
    if (FAILED(hr)) goto done;

    const UINT stride = (UINT)size_px * 4;
    const UINT bytes = stride * (UINT)size_px;
    uint32_t *pixels = (uint32_t *)malloc(bytes);
    if (!pixels) goto done;

    hr = converter->lpVtbl->CopyPixels(converter, NULL, stride, bytes, (BYTE *)pixels);
    if (FAILED(hr))
    {
        free(pixels);
        goto done;
    }

    icon = Icon__FromBGRA32(pixels, size_px, size_px);
    free(pixels);

done:
    SAFE_RELEASE(converter);
    SAFE_RELEASE(scaler);
    SAFE_RELEASE(frame);
    SAFE_RELEASE(decoder);
    SAFE_RELEASE(factory);

    (void)hr;
    return icon;
}
