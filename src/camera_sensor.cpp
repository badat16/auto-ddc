#include "camera_sensor.h"

#include <mferror.h>
#include <algorithm>
#include <cmath>
#include <limits>

namespace {

template <typename T>
void SafeRelease(T*& ptr) {
    if (ptr) {
        ptr->Release();
        ptr = nullptr;
    }
}

bool IsUncompressedYuv(const GUID& sub) {
    return sub == MFVideoFormat_YUY2 ||
           sub == MFVideoFormat_NV12 ||
           sub == MFVideoFormat_I420 ||
           sub == MFVideoFormat_YV12 ||
           sub == MFVideoFormat_UYVY;
}

bool IsUncompressedRgb(const GUID& sub) {
    return sub == MFVideoFormat_RGB24 || sub == MFVideoFormat_RGB32;
}

} // namespace

CameraLightSensor::~CameraLightSensor() {
    Close();
    ShutdownMF();
}

bool CameraLightSensor::InitMF() {
    if (mfInitialized_) return true;
    HRESULT hr = MFStartup(MF_VERSION, MFSTARTUP_LITE);
    if (SUCCEEDED(hr)) {
        mfInitialized_ = true;
        return true;
    }
    return false;
}

void CameraLightSensor::ShutdownMF() {
    Close();
    if (mfInitialized_) {
        MFShutdown();
        mfInitialized_ = false;
    }
}

std::vector<CameraDeviceInfo> CameraLightSensor::EnumerateCameras() {
    std::vector<CameraDeviceInfo> result;

    IMFAttributes* attrs = nullptr;
    if (FAILED(MFCreateAttributes(&attrs, 1))) return result;

    HRESULT hr = attrs->SetGUID(
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
        MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID);
    if (FAILED(hr)) {
        SafeRelease(attrs);
        return result;
    }

    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    hr = MFEnumDeviceSources(attrs, &devices, &count);
    SafeRelease(attrs);
    if (FAILED(hr) || !devices) return result;

    for (UINT32 i = 0; i < count; ++i) {
        CameraDeviceInfo info;
        wchar_t* str = nullptr;
        UINT32 len = 0;

        if (SUCCEEDED(devices[i]->GetAllocatedString(MF_DEVSOURCE_ATTRIBUTE_FRIENDLY_NAME, &str, &len)) && str) {
            info.friendlyName = str;
            CoTaskMemFree(str);
            str = nullptr;
        } else {
            info.friendlyName = L"Camera #" + std::to_wstring(i + 1);
        }

        if (SUCCEEDED(devices[i]->GetAllocatedString(
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &str, &len)) && str) {
            info.symbolicLink = str;
            CoTaskMemFree(str);
            str = nullptr;
        }

        result.push_back(std::move(info));
        devices[i]->Release();
    }
    CoTaskMemFree(devices);
    return result;
}

bool CameraLightSensor::Open(const std::wstring& symbolicLink) {
    Close();
    if (!mfInitialized_ && !InitMF()) return false;

    IMFAttributes* attrs = nullptr;
    if (FAILED(MFCreateAttributes(&attrs, 1))) return false;
    if (FAILED(attrs->SetGUID(
            MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE,
            MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_GUID))) {
        SafeRelease(attrs);
        return false;
    }

    IMFActivate** devices = nullptr;
    UINT32 count = 0;
    HRESULT hr = MFEnumDeviceSources(attrs, &devices, &count);
    SafeRelease(attrs);
    if (FAILED(hr) || count == 0 || !devices) {
        if (devices) CoTaskMemFree(devices);
        return false;
    }

    UINT32 chosenIdx = 0;
    std::wstring chosenLink;
    bool foundMatch = false;

    for (UINT32 i = 0; i < count; ++i) {
        wchar_t* linkStr = nullptr;
        UINT32 len = 0;
        std::wstring link;
        if (SUCCEEDED(devices[i]->GetAllocatedString(
                MF_DEVSOURCE_ATTRIBUTE_SOURCE_TYPE_VIDCAP_SYMBOLIC_LINK, &linkStr, &len)) && linkStr) {
            link = linkStr;
            CoTaskMemFree(linkStr);
        }
        if (i == 0) chosenLink = link;
        if (!symbolicLink.empty() && link == symbolicLink) {
            chosenIdx = i;
            chosenLink = link;
            foundMatch = true;
            break;
        }
    }
    (void)foundMatch;

    hr = devices[chosenIdx]->ActivateObject(IID_PPV_ARGS(&source_));
    for (UINT32 i = 0; i < count; ++i) {
        devices[i]->Release();
    }
    CoTaskMemFree(devices);

    if (FAILED(hr) || !source_) {
        Close();
        return false;
    }

    // Query exposure control if supported by the webcam driver.
    hasExposureRange_ = false;
    if (SUCCEEDED(source_->QueryInterface(IID_PPV_ARGS(&camControl_))) && camControl_) {
        long step = 0, defVal = 0, caps = 0;
        if (SUCCEEDED(camControl_->GetRange(CameraControl_Exposure, &expMin_, &expMax_, &step, &defVal, &caps))) {
            if (expMax_ > expMin_) {
                hasExposureRange_ = true;
            }
        }
    }

    // Disable hardware/GPU transforms to avoid allocating D3D11/DXGI memory (~15-30 MB saved).
    IMFAttributes* readerAttrs = nullptr;
    if (SUCCEEDED(MFCreateAttributes(&readerAttrs, 2))) {
        readerAttrs->SetUINT32(MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, FALSE);
        readerAttrs->SetUINT32(MF_SOURCE_READER_ENABLE_VIDEO_PROCESSING, FALSE);
    }

    hr = MFCreateSourceReaderFromMediaSource(source_, readerAttrs, &reader_);
    SafeRelease(readerAttrs);

    if (FAILED(hr) || !reader_) {
        Close();
        return false;
    }

    if (!ConfigureLightestFormat()) {
        Close();
        return false;
    }

    activeLink_ = chosenLink;
    firstFrame_ = true;
    return true;
}

void CameraLightSensor::Close() {
    SafeRelease(reader_);
    SafeRelease(camControl_);
    if (source_) {
        source_->Shutdown();
        SafeRelease(source_);
    }
    width_ = 0;
    height_ = 0;
    stride_ = 0;
    pixelFormat_ = PixelFormat::Unknown;
    hasExposureRange_ = false;
    firstFrame_ = true;
    activeFormatInfo_.clear();
}

bool CameraLightSensor::ConfigureLightestFormat() {
    if (!reader_) return false;

    double bestScore = std::numeric_limits<double>::max();
    DWORD bestIdx = 0;
    bool foundAny = false;
    bool bestIsCompressed = false;

    for (DWORD idx = 0; ; ++idx) {
        IMFMediaType* mt = nullptr;
        HRESULT hr = reader_->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, idx, &mt);
        if (hr == MF_E_NO_MORE_TYPES) break;
        if (FAILED(hr) || !mt) continue;

        GUID subtype = GUID_NULL;
        UINT32 w = 0, h = 0;
        UINT32 fpsNum = 30, fpsDen = 1;
        mt->GetGUID(MF_MT_SUBTYPE, &subtype);
        MFGetAttributeSize(mt, MF_MT_FRAME_SIZE, &w, &h);
        MFGetAttributeRatio(mt, MF_MT_FRAME_RATE, &fpsNum, &fpsDen);
        SafeRelease(mt);

        if (w == 0 || h == 0) continue;

        double pixels = static_cast<double>(w) * static_cast<double>(h);
        double fps = (fpsDen > 0) ? (static_cast<double>(fpsNum) / static_cast<double>(fpsDen)) : 30.0;

        // Lower score = lighter on CPU and RAM.
        // Prefer uncompressed YUV (direct luma, zero decode), smallest resolution, lowest FPS.
        double formatPenalty = 1.0;
        bool compressed = false;
        if (IsUncompressedYuv(subtype)) {
            formatPenalty = 1.0;
        } else if (IsUncompressedRgb(subtype)) {
            formatPenalty = 2.0;
        } else {
            formatPenalty = 10.0; // MJPG/H264 requires CPU decode
            compressed = true;
        }

        double score = formatPenalty * (pixels / 1000.0) * (0.5 + fps / 30.0);
        if (score < bestScore) {
            bestScore = score;
            bestIdx = idx;
            bestIsCompressed = compressed;
            foundAny = true;
        }
    }

    if (!foundAny) return false;

    IMFMediaType* nativeType = nullptr;
    if (FAILED(reader_->GetNativeMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, bestIdx, &nativeType)) || !nativeType) {
        return false;
    }

    HRESULT hr = reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, nativeType);
    SafeRelease(nativeType);
    if (FAILED(hr)) return false;

    // If the best native type is compressed (e.g. MJPG-only webcam), ask MF to output YUY2 or NV12.
    if (bestIsCompressed) {
        IMFMediaType* outType = nullptr;
        if (SUCCEEDED(MFCreateMediaType(&outType))) {
            outType->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Video);
            outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_YUY2);
            if (FAILED(reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outType))) {
                outType->SetGUID(MF_MT_SUBTYPE, MFVideoFormat_NV12);
                reader_->SetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, nullptr, outType);
            }
            SafeRelease(outType);
        }
    }

    // Read back the actual negotiated media type.
    IMFMediaType* curType = nullptr;
    if (FAILED(reader_->GetCurrentMediaType(MF_SOURCE_READER_FIRST_VIDEO_STREAM, &curType)) || !curType) {
        return false;
    }

    GUID subtype = GUID_NULL;
    UINT32 fpsNum = 0, fpsDen = 1;
    curType->GetGUID(MF_MT_SUBTYPE, &subtype);
    MFGetAttributeSize(curType, MF_MT_FRAME_SIZE, &width_, &height_);
    MFGetAttributeRatio(curType, MF_MT_FRAME_RATE, &fpsNum, &fpsDen);

    UINT32 rawStride = 0;
    if (SUCCEEDED(curType->GetUINT32(MF_MT_DEFAULT_STRIDE, &rawStride))) {
        stride_ = static_cast<LONG>(rawStride);
    } else {
        stride_ = 0;
    }
    SafeRelease(curType);

    const wchar_t* fmtName = L"RAW";
    if (subtype == MFVideoFormat_YUY2) {
        pixelFormat_ = PixelFormat::YUY2;
        if (stride_ == 0) stride_ = static_cast<LONG>(width_ * 2);
        fmtName = L"YUY2";
    } else if (subtype == MFVideoFormat_UYVY) {
        pixelFormat_ = PixelFormat::UYVY;
        if (stride_ == 0) stride_ = static_cast<LONG>(width_ * 2);
        fmtName = L"UYVY";
    } else if (subtype == MFVideoFormat_NV12 || subtype == MFVideoFormat_I420 || subtype == MFVideoFormat_YV12) {
        pixelFormat_ = PixelFormat::PlanarY;
        if (stride_ == 0) stride_ = static_cast<LONG>(width_);
        fmtName = (subtype == MFVideoFormat_NV12) ? L"NV12" : L"I420";
    } else if (subtype == MFVideoFormat_RGB24) {
        pixelFormat_ = PixelFormat::RGB24;
        if (stride_ == 0) stride_ = static_cast<LONG>(width_ * 3);
        fmtName = L"RGB24";
    } else if (subtype == MFVideoFormat_RGB32) {
        pixelFormat_ = PixelFormat::RGB32;
        if (stride_ == 0) stride_ = static_cast<LONG>(width_ * 4);
        fmtName = L"RGB32";
    } else {
        pixelFormat_ = PixelFormat::Unknown;
        return false;
    }

    if (stride_ < 0) stride_ = -stride_;

    int fpsInt = (fpsDen > 0) ? static_cast<int>(fpsNum / fpsDen) : 0;
    activeFormatInfo_ = std::to_wstring(width_) + L"x" + std::to_wstring(height_) +
                        L" " + fmtName + L" @" + std::to_wstring(fpsInt) + L"fps";
    return (width_ > 0 && height_ > 0);
}

double CameraLightSensor::ComputeFrameLuma(const BYTE* data, DWORD length) const {
    if (!data || length == 0 || width_ == 0 || height_ == 0 || stride_ <= 0) return -1.0;

    // Sample a coarse grid (~40x30 = 1200 points) for < 5 microseconds CPU time.
    UINT32 stepX = std::max<UINT32>(1, width_ / 40);
    UINT32 stepY = std::max<UINT32>(1, height_ / 30);

    // Ignore outer 10% border to reduce bezel/vignette bias.
    UINT32 startX = width_ / 10;
    UINT32 endX = width_ - startX;
    UINT32 startY = height_ / 10;
    UINT32 endY = height_ - startY;

    double sum = 0.0;
    UINT32 count = 0;
    const DWORD uStride = static_cast<DWORD>(stride_);

    for (UINT32 y = startY; y < endY; y += stepY) {
        DWORD rowOffset = y * uStride;
        if (rowOffset >= length) break;

        for (UINT32 x = startX; x < endX; x += stepX) {
            double luma = 0.0;
            if (pixelFormat_ == PixelFormat::YUY2) {
                DWORD idx = rowOffset + x * 2;
                if (idx >= length) break;
                luma = data[idx];
            } else if (pixelFormat_ == PixelFormat::UYVY) {
                DWORD idx = rowOffset + x * 2 + 1;
                if (idx >= length) break;
                luma = data[idx];
            } else if (pixelFormat_ == PixelFormat::PlanarY) {
                DWORD idx = rowOffset + x;
                if (idx >= length) break;
                luma = data[idx];
            } else if (pixelFormat_ == PixelFormat::RGB24) {
                DWORD idx = rowOffset + x * 3;
                if (idx + 2 >= length) break;
                luma = 0.114 * data[idx] + 0.587 * data[idx + 1] + 0.299 * data[idx + 2];
            } else if (pixelFormat_ == PixelFormat::RGB32) {
                DWORD idx = rowOffset + x * 4;
                if (idx + 2 >= length) break;
                luma = 0.114 * data[idx] + 0.587 * data[idx + 1] + 0.299 * data[idx + 2];
            } else {
                return -1.0;
            }
            sum += luma;
            ++count;
        }
    }

    if (count == 0) return -1.0;
    return std::clamp((sum / static_cast<double>(count)) / 255.0, 0.0, 1.0);
}

AmbientReading CameraLightSensor::ReadSample(bool useExposureComp) {
    AmbientReading res;
    if (!reader_) {
        res.statusCode = EngineStatusCode::CameraNotOpen;
        return res;
    }

    // Flush queued frames so we always measure the live ambient light without spinning a drain loop.
    if (!firstFrame_) {
        reader_->Flush(MF_SOURCE_READER_FIRST_VIDEO_STREAM);
    }

    IMFSample* sample = nullptr;
    DWORD streamIdx = 0;
    DWORD flags = 0;
    LONGLONG timestamp = 0;

    // Retry a couple of times if MF returns a stream-tick or format-change notification.
    HRESULT hr = E_FAIL;
    for (int attempt = 0; attempt < 5; ++attempt) {
        SafeRelease(sample);
        hr = reader_->ReadSample(
            MF_SOURCE_READER_FIRST_VIDEO_STREAM,
            0,
            &streamIdx,
            &flags,
            &timestamp,
            &sample);

        if (FAILED(hr)) break;
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) {
            hr = E_FAIL;
            break;
        }
        if (sample) break;
    }

    if (FAILED(hr) || !sample) {
        SafeRelease(sample);
        res.statusCode = EngineStatusCode::CameraSignalLost;
        Close();
        return res;
    }

    firstFrame_ = false;

    IMFMediaBuffer* buffer = nullptr;
    hr = sample->ConvertToContiguousBuffer(&buffer);
    SafeRelease(sample);

    if (FAILED(hr) || !buffer) {
        res.statusCode = EngineStatusCode::CameraBufferError;
        return res;
    }

    BYTE* data = nullptr;
    DWORD maxLen = 0;
    DWORD curLen = 0;
    double yNorm = -1.0;

    if (SUCCEEDED(buffer->Lock(&data, &maxLen, &curLen)) && data && curLen > 0) {
        yNorm = ComputeFrameLuma(data, curLen);
        buffer->Unlock();
    }
    SafeRelease(buffer);

    if (yNorm < 0.0) {
        res.statusCode = EngineStatusCode::CameraLumaError;
        return res;
    }

    res.valid = true;
    res.rawLumaPercent = yNorm * 100.0;

    // Combine pixel luma with webcam exposure EV if available and enabled.
    double ambientNorm = yNorm;
    if (useExposureComp && camControl_ && hasExposureRange_) {
        long expVal = 0;
        long expFlags = 0;
        if (SUCCEEDED(camControl_->Get(CameraControl_Exposure, &expVal, &expFlags))) {
            res.hasExposure = true;
            res.exposureEv = expVal;

            // Scene brightness in EV units: log2(Y) - exposure_log2_sec
            double safeY = std::max(yNorm, 0.015);
            double sceneEv = std::log2(safeY) - static_cast<double>(expVal);

            // Map hardware exposure bounds to [0.0, 1.0]
            double darkEv = -3.0 - static_cast<double>(expMax_);
            double brightEv = -0.3 - static_cast<double>(expMin_);
            if (brightEv > darkEv + 0.5) {
                ambientNorm = std::clamp((sceneEv - darkEv) / (brightEv - darkEv), 0.0, 1.0);
            }
        }
    }

    res.ambientPercent = ambientNorm * 100.0;
    res.statusCode = EngineStatusCode::Active;
    return res;
}
