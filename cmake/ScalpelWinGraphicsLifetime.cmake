# SCALPEL+ R10.9: the FL26 dump shows a D3D11 driver release from the
# CRT on-exit table under the DLL loader lock. Keep native Windows HWNDs,
# GDI presentation, and DXGI monitor/vblank enumeration, but prevent JUCE
# from creating ANY D3D11 render device or GPU-backed image in this module.
# The separately owned, editor-scoped X-RAY compute backend is unchanged.
# Exact-source replacements deliberately fail configuration on JUCE drift.
function(scalpel_replace_pinned path before after marker)
  file(READ "${path}" source)
  string(REPLACE "\r\n" "\n" source "${source}")
  string(FIND "${source}" "${marker}" already)
  if(NOT already EQUAL -1)
    return()
  endif()
  string(FIND "${source}" "${before}" found)
  if(found EQUAL -1)
    message(FATAL_ERROR "SCALPEL R10.9 pinned JUCE source changed: ${path} (${marker})")
  endif()
  string(REPLACE "${before}" "${after}" source "${source}")
  file(WRITE "${path}" "${source}")
endfunction()

set(windowing "${juce_SOURCE_DIR}/modules/juce_gui_basics/native/juce_Windowing_windows.cpp")
scalpel_replace_pinned("${windowing}"
  "return new HWNDComponentPeer { *this, styleFlags, (HWND) parentHWND, false, 1 };"
  "return new HWNDComponentPeer { *this, styleFlags, (HWND) parentHWND, false, 0 }; // SCALPEL_R109_NATIVE_GDI"
  "SCALPEL_R109_NATIVE_GDI")
scalpel_replace_pinned("${windowing}"
  "contextDescriptorList<GDIRenderContext, D2DRenderContext>;"
  "contextDescriptorList<GDIRenderContext>; // SCALPEL_R109_GDI_ONLY"
  "SCALPEL_R109_GDI_ONLY")

set(native_image "${juce_SOURCE_DIR}/modules/juce_graphics/native/juce_Direct2DImage_windows.cpp")
scalpel_replace_pinned("${native_image}" [=[
    SharedResourcePointer<DirectX> directX;

    if (directX->adapters.getFactory() == nullptr)
    {
        // Make sure the DXGI factory exists
        //
        // The caller may be trying to create an Image from a static variable; if this is a DLL, then this is
        // probably called from DllMain. You can't create a DXGI factory from DllMain, so fall back to a
        // software image.
        return new SoftwarePixelData { format, width, height, clearImage };
    }

    return new Direct2DPixelData (format, width, height, clearImage);]=] [=[
    // SCALPEL_R109_SOFTWARE_IMAGES: includes decoders, cache and implicit image creation.
    return new SoftwarePixelData { format, width, height, clearImage };]=]
  "SCALPEL_R109_SOFTWARE_IMAGES")

# Even the GDI peer uses VBlankDispatcher, which in JUCE 8.0.4 enumerates
# DirectX adapters. Preserve IDXGIOutput/monitor information for smooth
# native repaint scheduling, but don't construct an unused D3D/D2D device.
set(directx "${juce_SOURCE_DIR}/modules/juce_graphics/native/juce_DirectX_windows.h")
scalpel_replace_pinned("${directx}" [=[
        // This flag adds support for surfaces with a different color channel ordering
        // than the API default. It is required for compatibility with Direct2D.
        const auto creationFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;]=] [=[
        // SCALPEL_R109_OUTPUT_ONLY: retain DXGI outputs for the existing VBlankDispatcher.
        #if 0
        const auto creationFlags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;]=]
  "SCALPEL_R109_OUTPUT_ONLY")
scalpel_replace_pinned("${directx}" [=[
        if (const auto hr = d2dFactory->CreateDevice (result->dxgiDevice, result->direct2DDevice.resetAndGetPointerAddress()); FAILED (hr))
            return {};

        return result;]=] [=[
        if (const auto hr = d2dFactory->CreateDevice (result->dxgiDevice, result->direct2DDevice.resetAndGetPointerAddress()); FAILED (hr))
            return {};
        #endif // SCALPEL_R109_OUTPUT_ONLY_END

        return result;]=]
  "SCALPEL_R109_OUTPUT_ONLY_END")
message(STATUS "SCALPEL R10.9: native GDI + CPU image storage + DXGI output-only vblank")
