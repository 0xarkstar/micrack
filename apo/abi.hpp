#pragma once

// Zig's MinGW headers provide audioapotypes.h but not audioenginebaseapo.h.
// Local x64 COM layout and vtable declarations checked against Windows SDK
// 10.0.26100 (audiomediatype, audioenginebaseapo and audioengineextensionapo).
#include <windows.h>
#include <initguid.h> // Define the endpoint property keys absent from MinGW's uuid library.
#include <mmdeviceapi.h>
#if __has_include(<audioengineextensionapo.h>)
#include <audioengineextensionapo.h>
#else
#include <audioapotypes.h>
#endif
#include <cstddef>

namespace micapo::abi {

inline constexpr CLSID captureId{0x9844f93b,0xcac2,0x4721,{0x8e,0x66,0x37,0x45,0xae,0x83,0x71,0x4d}};
inline constexpr IID objectId{0xfd7f2b29,0x24d0,0x4b5c,{0xb1,0x77,0x59,0x2c,0x39,0xf9,0xca,0x10}};
inline constexpr IID rtId{0x9e1d6a6d,0xddbc,0x4e95,{0xa4,0xc7,0xad,0x64,0xba,0x37,0x84,0x6c}};
inline constexpr IID configId{0x0e5ed805,0xaba6,0x49c3,{0x8f,0x9a,0x2b,0x8c,0x88,0x9c,0x4f,0xa8}};
inline constexpr IID effectsId{0x5fa00f27,0xadd6,0x499a,{0x8a,0x9d,0x6b,0x98,0x52,0x1f,0xa7,0x5b}};
inline constexpr IID effects2Id{0xbafe99d2,0x7436,0x44ce,{0x9e,0x0e,0x4d,0x89,0xaf,0xbf,0xff,0x56}};
inline constexpr GUID float32{3,0,0x10,{0x80,0,0,0xaa,0,0x38,0x9b,0x71}};
inline constexpr GUID modeRaw{0x9e90ea20,0xb493,0x4fd1,{0xa1,0xa8,0x7e,0x13,0x61,0xa9,0x56,0xcf}};
inline constexpr GUID modeDefault{0xc18e2f7e,0x933d,0x4965,{0xb7,0xd1,0x1e,0xef,0x22,0x8d,0x2a,0xf3}};
inline constexpr GUID modeCommunications{0x98951333,0xb9cd,0x48b1,{0xa0,0xa3,0xff,0x40,0x68,0x2d,0x73,0xf7}};

constexpr UINT32 descriptorSignature = 0x41434453; // ACDS
constexpr UINT32 propertySignature = 0x41435053;   // ACPS
constexpr UINT32 propertyV2Signature = 0x41435032; // ACP2

#ifndef __IAudioProcessingObject_INTERFACE_DEFINED__
constexpr HRESULT APOERR_ALREADY_INITIALIZED = HRESULT(0x887d0001u);
constexpr HRESULT APOERR_NOT_INITIALIZED = HRESULT(0x887d0002u);
constexpr HRESULT APOERR_FORMAT_NOT_SUPPORTED = HRESULT(0x887d0003u);
constexpr HRESULT APOERR_INVALID_APO_CLSID = HRESULT(0x887d0004u);
constexpr HRESULT APOERR_BUFFERS_OVERLAP = HRESULT(0x887d0005u);
constexpr HRESULT APOERR_ALREADY_UNLOCKED = HRESULT(0x887d0006u);
constexpr HRESULT APOERR_NUM_CONNECTIONS_INVALID = HRESULT(0x887d0007u);
constexpr HRESULT APOERR_INVALID_OUTPUT_MAXFRAMECOUNT = HRESULT(0x887d0008u);
constexpr HRESULT APOERR_INVALID_CONNECTION_FORMAT = HRESULT(0x887d0009u);
constexpr HRESULT APOERR_APO_LOCKED = HRESULT(0x887d000au);

struct UNCOMPRESSEDAUDIOFORMAT {
    GUID guidFormatType;
    DWORD dwSamplesPerFrame, dwBytesPerSampleContainer, dwValidBitsPerSample;
    FLOAT fFramesPerSecond;
    DWORD dwChannelMask;
};

struct IAudioMediaType : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE IsCompressedFormat(BOOL*) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsEqual(IAudioMediaType*, DWORD*) = 0;
    virtual const WAVEFORMATEX* STDMETHODCALLTYPE GetAudioFormat() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetUncompressedAudioFormat(UNCOMPRESSEDAUDIOFORMAT*) = 0;
};

struct APO_CONNECTION_DESCRIPTOR {
    UINT32 Type;
    UINT_PTR pBuffer;
    UINT32 u32MaxFrameCount;
    IAudioMediaType* pFormat;
    UINT32 u32Signature;
};

struct APO_CONNECTION_PROPERTY_V2 {
    APO_CONNECTION_PROPERTY property;
    UINT64 u64QPCTime;
};

struct APO_REG_PROPERTIES {
    CLSID clsid;
    UINT32 Flags;
    WCHAR szFriendlyName[256], szCopyrightInfo[256];
    UINT32 u32MajorVersion, u32MinorVersion;
    UINT32 u32MinInputConnections, u32MaxInputConnections;
    UINT32 u32MinOutputConnections, u32MaxOutputConnections;
    UINT32 u32MaxInstances, u32NumAPOInterfaces;
    IID iidAPOInterfaceList[1];
};

struct APOInitBaseStruct {
    UINT32 cbSize;
    CLSID clsid;
};

struct APOInitSystemEffects {
    APOInitBaseStruct APOInit;
    IPropertyStore* pAPOEndpointProperties;
    IPropertyStore* pAPOSystemEffectsProperties;
    void* pReserved;
    IMMDeviceCollection* pDeviceCollection;
};

struct APOInitSystemEffects2 {
    APOInitBaseStruct APOInit;
    IPropertyStore* pAPOEndpointProperties;
    IPropertyStore* pAPOSystemEffectsProperties;
    void* pReserved;
    IMMDeviceCollection* pDeviceCollection;
    UINT nSoftwareIoDeviceInCollection, nSoftwareIoConnectorIndex;
    GUID AudioProcessingMode;
    BOOL InitializeForDiscoveryOnly;
};

struct APOInitSystemEffects3 {
    APOInitBaseStruct APOInit;
    IPropertyStore* pAPOEndpointProperties;
    IServiceProvider* pServiceProvider;
    IMMDeviceCollection* pDeviceCollection;
    UINT nSoftwareIoDeviceInCollection, nSoftwareIoConnectorIndex;
    GUID AudioProcessingMode;
    BOOL InitializeForDiscoveryOnly;
};

struct IAudioProcessingObject : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE Reset() = 0;
    virtual HRESULT STDMETHODCALLTYPE GetLatency(HNSTIME*) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetRegistrationProperties(APO_REG_PROPERTIES**) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(UINT32, BYTE*) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsInputFormatSupported(IAudioMediaType*, IAudioMediaType*, IAudioMediaType**) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(IAudioMediaType*, IAudioMediaType*, IAudioMediaType**) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetInputChannelCount(UINT32*) = 0;
};

struct IAudioProcessingObjectRT : IUnknown {
    virtual void STDMETHODCALLTYPE APOProcess(UINT32, APO_CONNECTION_PROPERTY**, UINT32, APO_CONNECTION_PROPERTY**) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32) = 0;
};

struct IAudioProcessingObjectConfiguration : IUnknown {
    virtual HRESULT STDMETHODCALLTYPE LockForProcess(UINT32, APO_CONNECTION_DESCRIPTOR**, UINT32, APO_CONNECTION_DESCRIPTOR**) = 0;
    virtual HRESULT STDMETHODCALLTYPE UnlockForProcess() = 0;
};

struct IAudioSystemEffects : IUnknown {};
struct IAudioSystemEffects2 : IAudioSystemEffects {
    virtual HRESULT STDMETHODCALLTYPE GetEffectsList(LPGUID*, UINT*, HANDLE) = 0;
};

#endif

static_assert(sizeof(void*) == 8 && sizeof(UNCOMPRESSEDAUDIOFORMAT) == 36);
static_assert(sizeof(APO_CONNECTION_DESCRIPTOR) == 40 && offsetof(APO_CONNECTION_DESCRIPTOR, pFormat) == 24);
static_assert(sizeof(APO_CONNECTION_PROPERTY) == 24 && sizeof(APO_CONNECTION_PROPERTY_V2) == 32);
static_assert(sizeof(APO_REG_PROPERTIES) == 1092 && offsetof(APO_REG_PROPERTIES, iidAPOInterfaceList) == 1076);
static_assert(sizeof(APOInitSystemEffects) == 56 && offsetof(APOInitSystemEffects, pAPOEndpointProperties) == 24);
static_assert(sizeof(APOInitSystemEffects2) == 88 && offsetof(APOInitSystemEffects2, AudioProcessingMode) == 64);
static_assert(sizeof(APOInitSystemEffects3) == 80 && offsetof(APOInitSystemEffects3, AudioProcessingMode) == 56);
} // namespace micapo::abi
