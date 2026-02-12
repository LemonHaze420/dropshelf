#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "dragdrop_ole.h"

#include "selection_payload.h"

#include <objidl.h>
#include <ole2.h>
#include <shellapi.h>
#include <shlobj.h>

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

typedef struct FormatEnum {
    IEnumFORMATETCVtbl *lpVtbl;
    LONG ref;
    FORMATETC *fmts;
    ULONG count;
    ULONG index;
} FormatEnum;

typedef struct DataObject {
    IDataObjectVtbl *lpVtbl;
    LONG ref;
    FORMATETC fmt;
    STGMEDIUM stg;
} DataObject;

typedef struct DropSource {
    IDropSourceVtbl *lpVtbl;
    LONG ref;
} DropSource;

static HRESULT STDMETHODCALLTYPE FormatEnum_QueryInterface(IEnumFORMATETC *self, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IEnumFORMATETC))
    {
        *ppv = self;
        self->lpVtbl->AddRef(self);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE FormatEnum_AddRef(IEnumFORMATETC *self)
{
    FormatEnum *e = (FormatEnum *)self;
    return (ULONG)InterlockedIncrement(&e->ref);
}

static ULONG STDMETHODCALLTYPE FormatEnum_Release(IEnumFORMATETC *self)
{
    FormatEnum *e = (FormatEnum *)self;
    ULONG r = (ULONG)InterlockedDecrement(&e->ref);
    if (r == 0)
    {
        free(e->fmts);
        free(e);
    }
    return r;
}

static HRESULT STDMETHODCALLTYPE FormatEnum_Next(IEnumFORMATETC *self, ULONG celt, FORMATETC *rgelt, ULONG *pceltFetched)
{
    FormatEnum *e = (FormatEnum *)self;
    if (!rgelt) return E_POINTER;

    ULONG fetched = 0;
    while (fetched < celt && e->index < e->count)
    {
        rgelt[fetched++] = e->fmts[e->index++];
    }

    if (pceltFetched) *pceltFetched = fetched;
    return fetched == celt ? S_OK : S_FALSE;
}

static HRESULT STDMETHODCALLTYPE FormatEnum_Skip(IEnumFORMATETC *self, ULONG celt)
{
    FormatEnum *e = (FormatEnum *)self;
    ULONG left = e->count - e->index;
    if (celt > left)
    {
        e->index = e->count;
        return S_FALSE;
    }
    e->index += celt;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE FormatEnum_Reset(IEnumFORMATETC *self)
{
    FormatEnum *e = (FormatEnum *)self;
    e->index = 0;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE FormatEnum_Clone(IEnumFORMATETC *self, IEnumFORMATETC **ppenum)
{
    if (!ppenum) return E_POINTER;
    *ppenum = NULL;

    FormatEnum *e = (FormatEnum *)self;
    FormatEnum *c = (FormatEnum *)calloc(1, sizeof(*c));
    if (!c) return E_OUTOFMEMORY;

    c->lpVtbl = e->lpVtbl;
    c->ref = 1;
    c->count = e->count;
    c->index = e->index;
    c->fmts = (FORMATETC *)malloc(sizeof(FORMATETC) * e->count);
    if (!c->fmts)
    {
        free(c);
        return E_OUTOFMEMORY;
    }
    memcpy(c->fmts, e->fmts, sizeof(FORMATETC) * e->count);
    *ppenum = (IEnumFORMATETC *)c;
    return S_OK;
}

static IEnumFORMATETCVtbl g_FormatEnum_Vtbl = {
    FormatEnum_QueryInterface,
    FormatEnum_AddRef,
    FormatEnum_Release,
    FormatEnum_Next,
    FormatEnum_Skip,
    FormatEnum_Reset,
    FormatEnum_Clone,
};

static HRESULT STDMETHODCALLTYPE DataObject_QueryInterface(IDataObject *self, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDataObject))
    {
        *ppv = self;
        self->lpVtbl->AddRef(self);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE DataObject_AddRef(IDataObject *self)
{
    DataObject *d = (DataObject *)self;
    return (ULONG)InterlockedIncrement(&d->ref);
}

static ULONG STDMETHODCALLTYPE DataObject_Release(IDataObject *self)
{
    DataObject *d = (DataObject *)self;
    ULONG r = (ULONG)InterlockedDecrement(&d->ref);
    if (r == 0)
    {
        if (d->stg.tymed == TYMED_HGLOBAL && d->stg.hGlobal)
        {
            GlobalFree(d->stg.hGlobal);
        }
        free(d);
    }
    return r;
}

static HRESULT STDMETHODCALLTYPE DataObject_GetData(IDataObject *self, FORMATETC *pformatetcIn, STGMEDIUM *pmedium)
{
    if (!pformatetcIn || !pmedium) return E_POINTER;
    DataObject *d = (DataObject *)self;
    if (pformatetcIn->cfFormat != d->fmt.cfFormat) return DV_E_FORMATETC;
    if (!(pformatetcIn->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;

    pmedium->tymed = TYMED_HGLOBAL;
    pmedium->hGlobal = d->stg.hGlobal;
    pmedium->pUnkForRelease = (IUnknown *)self;
    self->lpVtbl->AddRef(self);
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE DataObject_GetDataHere(IDataObject *self, FORMATETC *pformatetc, STGMEDIUM *pmedium)
{
    (void)self; (void)pformatetc; (void)pmedium;
    return DATA_E_FORMATETC;
}

static HRESULT STDMETHODCALLTYPE DataObject_QueryGetData(IDataObject *self, FORMATETC *pformatetc)
{
    if (!pformatetc) return E_POINTER;
    DataObject *d = (DataObject *)self;
    if (pformatetc->cfFormat != d->fmt.cfFormat) return DV_E_FORMATETC;
    if (!(pformatetc->tymed & TYMED_HGLOBAL)) return DV_E_TYMED;
    if (pformatetc->dwAspect != DVASPECT_CONTENT) return DV_E_DVASPECT;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE DataObject_GetCanonicalFormatEtc(IDataObject *self, FORMATETC *pformatectIn, FORMATETC *pformatetcOut)
{
    (void)self; (void)pformatectIn;
    if (!pformatetcOut) return E_POINTER;
    pformatetcOut->ptd = NULL;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE DataObject_SetData(IDataObject *self, FORMATETC *pformatetc, STGMEDIUM *pmedium, BOOL fRelease)
{
    (void)self; (void)pformatetc; (void)pmedium; (void)fRelease;
    return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE DataObject_EnumFormatEtc(IDataObject *self, DWORD dwDirection, IEnumFORMATETC **ppenumFormatEtc)
{
    if (!ppenumFormatEtc) return E_POINTER;
    *ppenumFormatEtc = NULL;
    if (dwDirection != DATADIR_GET) return E_NOTIMPL;

    DataObject *d = (DataObject *)self;
    FormatEnum *e = (FormatEnum *)calloc(1, sizeof(*e));
    if (!e) return E_OUTOFMEMORY;

    e->lpVtbl = &g_FormatEnum_Vtbl;
    e->ref = 1;
    e->count = 1;
    e->index = 0;
    e->fmts = (FORMATETC *)malloc(sizeof(FORMATETC));
    if (!e->fmts)
    {
        free(e);
        return E_OUTOFMEMORY;
    }
    e->fmts[0] = d->fmt;
    *ppenumFormatEtc = (IEnumFORMATETC *)e;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE DataObject_DAdvise(IDataObject *self, FORMATETC *pformatetc, DWORD advf, IAdviseSink *pAdvSink, DWORD *pdwConnection)
{
    (void)self; (void)pformatetc; (void)advf; (void)pAdvSink; (void)pdwConnection;
    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE DataObject_DUnadvise(IDataObject *self, DWORD dwConnection)
{
    (void)self; (void)dwConnection;
    return OLE_E_ADVISENOTSUPPORTED;
}

static HRESULT STDMETHODCALLTYPE DataObject_EnumDAdvise(IDataObject *self, IEnumSTATDATA **ppenumAdvise)
{
    (void)self; (void)ppenumAdvise;
    return OLE_E_ADVISENOTSUPPORTED;
}

static IDataObjectVtbl g_DataObject_Vtbl = {
    DataObject_QueryInterface,
    DataObject_AddRef,
    DataObject_Release,
    DataObject_GetData,
    DataObject_GetDataHere,
    DataObject_QueryGetData,
    DataObject_GetCanonicalFormatEtc,
    DataObject_SetData,
    DataObject_EnumFormatEtc,
    DataObject_DAdvise,
    DataObject_DUnadvise,
    DataObject_EnumDAdvise,
};

static HRESULT STDMETHODCALLTYPE DropSource_QueryInterface(IDropSource *self, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    *ppv = NULL;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_IDropSource))
    {
        *ppv = self;
        self->lpVtbl->AddRef(self);
        return S_OK;
    }
    return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE DropSource_AddRef(IDropSource *self)
{
    DropSource *d = (DropSource *)self;
    return (ULONG)InterlockedIncrement(&d->ref);
}

static ULONG STDMETHODCALLTYPE DropSource_Release(IDropSource *self)
{
    DropSource *d = (DropSource *)self;
    ULONG r = (ULONG)InterlockedDecrement(&d->ref);
    if (r == 0) free(d);
    return r;
}

static HRESULT STDMETHODCALLTYPE DropSource_QueryContinueDrag(IDropSource *self, BOOL fEscapePressed, DWORD grfKeyState)
{
    (void)self;
    if (fEscapePressed) return DRAGDROP_S_CANCEL;
    if (!(grfKeyState & MK_LBUTTON)) return DRAGDROP_S_DROP;
    return S_OK;
}

static HRESULT STDMETHODCALLTYPE DropSource_GiveFeedback(IDropSource *self, DWORD dwEffect)
{
    (void)self; (void)dwEffect;
    return DRAGDROP_S_USEDEFAULTCURSORS;
}

static IDropSourceVtbl g_DropSource_Vtbl = {
    DropSource_QueryInterface,
    DropSource_AddRef,
    DropSource_Release,
    DropSource_QueryContinueDrag,
    DropSource_GiveFeedback,
};

bool DragDrop_BeginSelection(HWND hwnd, const AppState *s, int start_index)
{
    (void)hwnd;
    if (!s) return false;

    HGLOBAL payload = Payload_MakeHDropFromSelection(s, start_index);
    CLIPFORMAT cf = CF_HDROP;
    if (!payload)
    {
        payload = Payload_MakeUnicodeTextFromSelectionText(s, start_index);
        cf = CF_UNICODETEXT;
    }

    if (!payload) return false;

    DataObject *data = (DataObject *)calloc(1, sizeof(*data));
    if (!data)
    {
        GlobalFree(payload);
        return false;
    }

    data->lpVtbl = &g_DataObject_Vtbl;
    data->ref = 1;
    data->fmt = (FORMATETC){
        .cfFormat = cf,
        .ptd = NULL,
        .dwAspect = DVASPECT_CONTENT,
        .lindex = -1,
        .tymed = TYMED_HGLOBAL,
    };
    data->stg = (STGMEDIUM){
        .tymed = TYMED_HGLOBAL,
        .hGlobal = payload,
        .pUnkForRelease = NULL,
    };

    DropSource *src = (DropSource *)calloc(1, sizeof(*src));
    if (!src)
    {
        data->lpVtbl->Release((IDataObject *)data);
        return false;
    }

    src->lpVtbl = &g_DropSource_Vtbl;
    src->ref = 1;

    DWORD effect = DROPEFFECT_NONE;
    HRESULT hr = DoDragDrop((IDataObject *)data, (IDropSource *)src, DROPEFFECT_COPY, &effect);

    src->lpVtbl->Release((IDropSource *)src);
    data->lpVtbl->Release((IDataObject *)data);

    return SUCCEEDED(hr);
}
