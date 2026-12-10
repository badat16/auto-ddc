#pragma once

#include "i18n.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <strmif.h>

#include <string>
#include <vector>

struct CameraDeviceInfo {
    std::wstring friendlyName;
    std::wstring symbolicLink;
};

struct AmbientReading {
    bool valid = false;
    double rawLumaPercent = 0.0;      // Pure pixel luma 0..100
    double ambientPercent = 0.0;      // Final ambient score 0..100 (with optional exposure comp)
    bool hasExposure = false;
    long exposureEv = 0;              // Raw IAMCameraControl exposure value (log2 sec)
    EngineStatusCode statusCode = EngineStatusCode::CameraNotOpen;
};

class CameraLightSensor {
public:
    CameraLightSensor() = default;
    ~CameraLightSensor();

    CameraLightSensor(const CameraLightSensor&) = delete;
    CameraLightSensor& operator=(const CameraLightSensor&) = delete;

    // Must be called on the worker thread before using Media Foundation.
    bool InitMF();
    void ShutdownMF();

    // Enumerate available video capture devices.
    static std::vector<CameraDeviceInfo> EnumerateCameras();

    // Open camera by symbolic link (empty = first available).
    bool Open(const std::wstring& symbolicLink);
    void Close();
    bool IsOpen() const { return reader_ != nullptr; }

    // Grab the latest frame (flushing stale frames) and compute ambient light.
    AmbientReading ReadSample(bool useExposureComp);

    std::wstring GetActiveFormatInfo() const { return activeFormatInfo_; }
    std::wstring GetActiveCameraLink() const { return activeLink_; }

private:
    enum class PixelFormat {
        Unknown,
        YUY2,
        UYVY,
        PlanarY, // NV12, I420, YV12
        RGB24,
        RGB32
    };

    bool ConfigureLightestFormat();
    double ComputeFrameLuma(const BYTE* data, DWORD length) const;

    bool mfInitialized_ = false;
    IMFMediaSource* source_ = nullptr;
    IMFSourceReader* reader_ = nullptr;
    IAMCameraControl* camControl_ = nullptr;

    bool hasExposureRange_ = false;
    long expMin_ = -11;
    long expMax_ = -2;

    UINT32 width_ = 0;
    UINT32 height_ = 0;
    LONG stride_ = 0;
    PixelFormat pixelFormat_ = PixelFormat::Unknown;
    bool firstFrame_ = true;

    std::wstring activeLink_;
    std::wstring activeFormatInfo_;
};
