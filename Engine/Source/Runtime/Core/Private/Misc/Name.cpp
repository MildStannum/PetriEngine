#include "Core/Misc/Name.h"

#include "Core/Containers/Array.h"
#include "Core/Containers/Map.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Hash.h"

#include <mutex>

namespace
{
class PNameRegistry
{
public:
    // Global names are created before main(), so the registry is created when it is first used.
    static PNameRegistry& Get()
    {
        static PNameRegistry Registry;
        return Registry;
    }

    PNameRegistry()
    {
        Texts.Add(PUniquePtr<PString>::Make());
    }

    uint32 Register(PStringView Text)
    {
        if (Text.IsEmpty())
        {
            return 0;
        }

        const PString Key(Text);
        const std::scoped_lock Lock(Mutex);
        if (const uint32* Id = Ids.Find(Key))
        {
            return *Id;
        }
        const uint32 Id = static_cast<uint32>(Texts.Add(PUniquePtr<PString>::Make(Key)));
        Ids.Add(Key, Id);
        return Id;
    }

    const PString& GetText(uint32 Id)
    {
        const std::scoped_lock Lock(Mutex);
        return *Texts[static_cast<int32>(Id)];
    }

private:
    std::mutex Mutex;
    PMap<PString, uint32> Ids;

    // Allocated one by one, so that references stay valid. The first is the empty name.
    PArray<PUniquePtr<PString>> Texts;
};
}

PName::PName(const char* Text) : PName(PStringView(Text))
{
}

PName::PName(PStringView Text) : Id(PNameRegistry::Get().Register(Text))
{
}

bool PName::IsNone() const
{
    return Id == 0;
}

const PString& PName::ToString() const
{
    return PNameRegistry::Get().GetText(Id);
}

uint64 PName::GetHash() const
{
    return PHash::Combine(0, Id);
}
