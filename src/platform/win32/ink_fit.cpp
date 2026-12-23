#include "ink_fit.h"

#include <windows.h>
#include <objbase.h>
#include <oleauto.h>
#include <msinkaut.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>

namespace {

// IID_IInkDisp from msinkaut.h. Declared locally so the build does not need
// to compile the MIDL-generated msinkaut_i.c GUID table.
const GUID kIInkDispIid = {
    0x9d398fa0, 0xc4e2, 0x4fcd, { 0x99, 0x73, 0x97, 0x5c, 0xaa, 0xf4, 0x7e, 0xa6 }
};

IInkDisp* CreateInkDisp() {
    const wchar_t* progIds[] = { L"msinkaut.InkObject.1", L"msinkaut.InkObject" };
    for (const wchar_t* progId : progIds) {
        CLSID clsid{};
        if (FAILED(CLSIDFromProgID(progId, &clsid))) continue;
        IInkDisp* ink = nullptr;
        HRESULT hr = CoCreateInstance(clsid, nullptr, CLSCTX_INPROC_SERVER,
                                      kIInkDispIid, reinterpret_cast<void**>(&ink));
        if (SUCCEEDED(hr) && ink) return ink;
    }
    return nullptr;
}

IInkDisp* InkInstance() {
    static bool tried = false;
    static IInkDisp* ink = nullptr;
    if (!tried) {
        tried = true;
        ink = CreateInkDisp();
    }
    return ink;
}

}  // namespace

namespace inkfit {

bool FitCubicChain(const std::vector<Point>& points, std::vector<Point>& out) {
    out.clear();
    if (points.size() < 2 || points.size() > 200000) return false;
    for (const Point& p : points) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    }
    IInkDisp* ink = InkInstance();
    if (!ink) return false;

    double minX = points[0].x, maxX = points[0].x;
    double minY = points[0].y, maxY = points[0].y;
    for (const Point& p : points) {
        minX = std::min(minX, (double)p.x);
        maxX = std::max(maxX, (double)p.x);
        minY = std::min(minY, (double)p.y);
        maxY = std::max(maxY, (double)p.y);
    }
    double extent = std::max(maxX - minX, maxY - minY);
    if (extent < 1e-7) return false;
    double maxAbs = std::max(std::max(std::abs(minX), std::abs(maxX)),
                             std::max(std::abs(minY), std::abs(maxY)));
    // The Ink API transfers integer packet coordinates only. Pick a scale from
    // the stroke extent so both document coordinates and normalized image
    // annotation coordinates keep sub-pixel precision after the round trip.
    double scale = 1000000.0 / extent;
    scale = std::clamp(scale, 16.0, 1000000.0);
    if (maxAbs > 1e-7 && maxAbs * scale > 1e9) scale = 1e9 / maxAbs;
    if (scale < 1.0) return false;

    ULONG count = (ULONG)(points.size() * 2);
    SAFEARRAY* sa = SafeArrayCreateVector(VT_I4, 0, count);
    if (!sa) return false;
    int* raw = nullptr;
    if (FAILED(SafeArrayAccessData(sa, reinterpret_cast<void**>(&raw))) || !raw) {
        SafeArrayDestroy(sa);
        return false;
    }
    for (size_t i = 0; i < points.size(); i++) {
        raw[i * 2] = (int)std::llround((double)points[i].x * scale);
        raw[i * 2 + 1] = (int)std::llround((double)points[i].y * scale);
    }
    SafeArrayUnaccessData(sa);

    VARIANT data;
    VariantInit(&data);
    data.vt = VT_ARRAY | VT_I4;
    data.parray = sa;
    VARIANT desc;
    VariantInit(&desc);
    IInkStrokeDisp* stroke = nullptr;
    HRESULT hr = ink->CreateStroke(data, desc, &stroke);
    VariantClear(&data);
    if (FAILED(hr) || !stroke) return false;

    VARIANT bp;
    VariantInit(&bp);
    hr = stroke->get_BezierPoints(&bp);
    stroke->Release();
    if (FAILED(hr) || !(bp.vt & VT_ARRAY) || !bp.parray) {
        VariantClear(&bp);
        return false;
    }
    SAFEARRAY* bsa = bp.parray;
    LONG lo = 0, hi = -1;
    if (FAILED(SafeArrayGetLBound(bsa, 1, &lo)) ||
        FAILED(SafeArrayGetUBound(bsa, 1, &hi)) || hi < lo) {
        VariantClear(&bp);
        return false;
    }
    LONG total = hi - lo + 1;
    if (total < 4 || (total % 2) != 0) {
        VariantClear(&bp);
        return false;
    }
    LONG pairs = total / 2;
    if (pairs < 4 || (pairs - 1) % 3 != 0) {
        VariantClear(&bp);
        return false;
    }
    VARTYPE elemType = (VARTYPE)(bp.vt & VT_TYPEMASK);
    std::vector<Point> fitted((size_t)pairs);
    bool ok = true;
    if (elemType == VT_I4) {
        int* vals = nullptr;
        if (SUCCEEDED(SafeArrayAccessData(bsa, reinterpret_cast<void**>(&vals))) && vals) {
            for (LONG i = 0; i < pairs; i++) {
                fitted[(size_t)i].x = (float)((double)vals[(size_t)i * 2] / scale);
                fitted[(size_t)i].y = (float)((double)vals[(size_t)i * 2 + 1] / scale);
            }
            SafeArrayUnaccessData(bsa);
        } else {
            ok = false;
        }
    } else if (elemType == VT_R4) {
        float* vals = nullptr;
        if (SUCCEEDED(SafeArrayAccessData(bsa, reinterpret_cast<void**>(&vals))) && vals) {
            for (LONG i = 0; i < pairs; i++) {
                fitted[(size_t)i].x = vals[(size_t)i * 2] / (float)scale;
                fitted[(size_t)i].y = vals[(size_t)i * 2 + 1] / (float)scale;
            }
            SafeArrayUnaccessData(bsa);
        } else {
            ok = false;
        }
    } else {
        for (LONG i = 0; i < pairs && ok; i++) {
            double x = 0.0, y = 0.0;
            LONG ix = i * 2;
            LONG iy = i * 2 + 1;
            HRESULT hx = SafeArrayGetElement(bsa, &ix, &x);
            HRESULT hy = SafeArrayGetElement(bsa, &iy, &y);
            if (FAILED(hx) || FAILED(hy)) {
                ok = false;
                break;
            }
            fitted[(size_t)i].x = (float)(x / scale);
            fitted[(size_t)i].y = (float)(y / scale);
        }
    }
    VariantClear(&bp);
    if (!ok) return false;
    for (const Point& p : fitted) {
        if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    }
    out = std::move(fitted);
    return true;
}

}  // namespace inkfit