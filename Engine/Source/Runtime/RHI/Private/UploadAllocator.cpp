#include "UploadAllocator.h"

#include "Core/Assert.h"
#include "D3D12Common.h"

PUploadAllocator::PUploadAllocator(PDevice& InDevice) : Device(InDevice)
{
}

PUploadAllocation PUploadAllocator::Allocate(uint64 Size, uint64 Alignment)
{
    PE_ASSERT(Size <= PDevice::UploadPageSize);

    uint64 Offset = (PageOffset + Alignment - 1) & ~(Alignment - 1);
    if (Offset + Size > PDevice::UploadPageSize)
    {
        ++PageIndex;
        Offset = 0;
    }
    if (PageIndex == Pages.Num())
    {
        PBufferDesc Desc;
        Desc.Size = PDevice::UploadPageSize;
        Desc.bCpuWritable = true;
        Pages.Add(Device.MakeBuffer(Desc, "Upload Page"));
    }
    PageOffset = Offset + Size;

    const PBuffer& Page = Pages[PageIndex];
    return {
        static_cast<uint8*>(Page.GetMappedData()) + Offset, Page.GetGpuAddress() + Offset, Page.GetNative(), Offset};
}

void PUploadAllocator::Reset()
{
    PageIndex = 0;
    PageOffset = 0;
}
