#include "Core/Misc/Settings.h"

#include "Core/Log.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"

namespace
{
PJsonValue Load()
{
    const PPath Path = PPaths::GetSettingsFile();
    if (!PFileSystem::Exists(Path))
    {
        return PJsonValue::MakeObject();
    }

    const PResult<PJsonValue> Loaded = PJson::Load(Path);
    if (!Loaded.IsOk())
    {
        PE_LOG(LogCore, Warning, "Using the default settings. {}", Loaded.GetError());
        return PJsonValue::MakeObject();
    }
    if (!Loaded.GetValue().IsObject())
    {
        PE_LOG(LogCore, Warning, "Using the default settings. {}: The root is not an object", Path);
        return PJsonValue::MakeObject();
    }
    return Loaded.GetValue();
}

PJsonValue& GetRoot()
{
    static PJsonValue Root = Load();
    return Root;
}

void Save()
{
    const PResult<void> Saved = PJson::Save(PPaths::GetSettingsFile(), GetRoot());
    if (!Saved.IsOk())
    {
        PE_LOG(LogCore, Warning, "{}", Saved.GetError());
    }
}
}

bool PSettings::GetBool(PStringView Key, bool bDefault)
{
    return GetRoot()[Key].GetBool(bDefault);
}

double PSettings::GetNumber(PStringView Key, double Default)
{
    return GetRoot()[Key].GetNumber(Default);
}

PString PSettings::GetString(PStringView Key, PStringView Default)
{
    return GetRoot()[Key].GetString(Default);
}

void PSettings::SetBool(PStringView Key, bool bValue)
{
    const PJsonValue& Current = GetRoot()[Key];
    if (!Current.IsBool() || Current.GetBool() != bValue)
    {
        GetRoot().Set(Key, bValue);
        Save();
    }
}

void PSettings::SetNumber(PStringView Key, double Value)
{
    const PJsonValue& Current = GetRoot()[Key];
    if (!Current.IsNumber() || Current.GetNumber() != Value)
    {
        GetRoot().Set(Key, Value);
        Save();
    }
}

void PSettings::SetString(PStringView Key, PStringView Value)
{
    const PJsonValue& Current = GetRoot()[Key];
    if (!Current.IsString() || !(Current.GetString() == Value))
    {
        GetRoot().Set(Key, Value);
        Save();
    }
}
