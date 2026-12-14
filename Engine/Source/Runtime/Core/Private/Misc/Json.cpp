#include "Core/Misc/Json.h"

#include "Core/Assert.h"
#include "Core/Platform/FileSystem.h"

// Its inline functions do not compile cleanly with /W4.
#pragma warning(push, 0)
#include <simdjson.h>
#pragma warning(pop)

#include <charconv>
#include <cmath>
#include <iterator>
#include <string_view>
#include <utility>

namespace
{
constexpr int32 IndentSize = 4;

// The default of 1024 overflows the stack in Debug, since values are read, written and freed recursively.
constexpr uint64 MaxDepth = 256;

PStringView ToView(std::string_view Text)
{
    return PStringView(Text.data(), static_cast<int32>(Text.size()));
}

std::string_view ToStdView(PStringView Text)
{
    return std::string_view(Text.GetData(), Text.Length());
}

// The parser has validated the element, so reading it by its type does not fail.
PJsonValue Convert(simdjson::dom::element Element)
{
    switch (Element.type())
    {
        case simdjson::dom::element_type::ARRAY:
        {
            PJsonValue Result = PJsonValue::MakeArray();
            const simdjson::dom::array Items = Element.get_array().value_unsafe();
            for (const simdjson::dom::element Item : Items)
            {
                Result.Add(Convert(Item));
            }
            return Result;
        }
        case simdjson::dom::element_type::OBJECT:
        {
            PJsonValue Result = PJsonValue::MakeObject();
            const simdjson::dom::object Members = Element.get_object().value_unsafe();
            for (const simdjson::dom::key_value_pair Member : Members)
            {
                Result.Set(ToView(Member.key), Convert(Member.value));
            }
            return Result;
        }
        case simdjson::dom::element_type::INT64:
        case simdjson::dom::element_type::UINT64:
        case simdjson::dom::element_type::DOUBLE:
            return Element.get_double().value_unsafe();
        case simdjson::dom::element_type::STRING:
            return ToView(Element.get_string().value_unsafe());
        case simdjson::dom::element_type::BOOL:
            return Element.get_bool().value_unsafe();
        default:
            return PJsonValue();
    }
}

double ToShortestDecimal(float Value)
{
    char Text[32];
    const std::to_chars_result Written = std::to_chars(std::begin(Text), std::end(Text), Value);
    double Result = 0.0;
    std::from_chars(Text, Written.ptr, Result);
    return Result;
}

void AppendLine(simdjson::builder::string_builder& Builder, int32 Depth)
{
    Builder.append('\n');
    for (int32 Index = 0; Index < Depth * IndentSize; ++Index)
    {
        Builder.append(' ');
    }
}

void AppendNumber(simdjson::builder::string_builder& Builder, double Number)
{
    constexpr double MaxExactInteger = 9007199254740992.0;
    const bool bInteger = std::abs(Number) <= MaxExactInteger && std::trunc(Number) == Number;
    // An integer has no negative zero.
    if (bInteger && !(Number == 0.0 && std::signbit(Number)))
    {
        Builder.append(static_cast<int64>(Number));
    }
    else
    {
        Builder.append(Number);
    }
}

bool HasOnlyNumbers(const PJsonValue& Array)
{
    for (int32 Index = 0; Index < Array.Num(); ++Index)
    {
        if (!Array[Index].IsNumber())
        {
            return false;
        }
    }
    return true;
}

void AppendValue(simdjson::builder::string_builder& Builder, const PJsonValue& Value, int32 Depth);

void AppendArray(simdjson::builder::string_builder& Builder, const PJsonValue& Array, int32 Depth)
{
    const bool bOneLine = HasOnlyNumbers(Array);
    Builder.start_array();
    for (int32 Index = 0; Index < Array.Num(); ++Index)
    {
        if (Index > 0)
        {
            Builder.append_comma();
        }
        if (!bOneLine)
        {
            AppendLine(Builder, Depth + 1);
        }
        else if (Index > 0)
        {
            Builder.append(' ');
        }
        AppendValue(Builder, Array[Index], Depth + 1);
    }
    if (!bOneLine)
    {
        AppendLine(Builder, Depth);
    }
    Builder.end_array();
}

void AppendObject(simdjson::builder::string_builder& Builder, const PJsonValue& Object, int32 Depth)
{
    Builder.start_object();
    bool bFirst = true;
    for (const PJsonMember& Member : Object.GetMembers())
    {
        if (!bFirst)
        {
            Builder.append_comma();
        }
        bFirst = false;
        AppendLine(Builder, Depth + 1);
        Builder.escape_and_append_with_quotes(ToStdView(Member.Key));
        Builder.append_colon();
        Builder.append(' ');
        AppendValue(Builder, Member.Value, Depth + 1);
    }
    if (!bFirst)
    {
        AppendLine(Builder, Depth);
    }
    Builder.end_object();
}

void AppendValue(simdjson::builder::string_builder& Builder, const PJsonValue& Value, int32 Depth)
{
    switch (Value.GetType())
    {
        case PJsonType::Null:
            Builder.append_null();
            break;
        case PJsonType::Bool:
            Builder.append(Value.GetBool());
            break;
        case PJsonType::Number:
            AppendNumber(Builder, Value.GetNumber());
            break;
        case PJsonType::String:
            Builder.escape_and_append_with_quotes(ToStdView(Value.GetString()));
            break;
        case PJsonType::Array:
            AppendArray(Builder, Value, Depth);
            break;
        case PJsonType::Object:
            AppendObject(Builder, Value, Depth);
            break;
    }
}
}

PJsonValue::PJsonValue(bool bValue) : Storage(bValue)
{
}

PJsonValue::PJsonValue(double Value) : Storage(Value)
{
}

PJsonValue::PJsonValue(float Value) : Storage(ToShortestDecimal(Value))
{
}

PJsonValue::PJsonValue(int32 Value) : Storage(static_cast<double>(Value))
{
}

PJsonValue::PJsonValue(int64 Value) : Storage(static_cast<double>(Value))
{
}

PJsonValue::PJsonValue(const char* Value) : Storage(PString(Value))
{
}

PJsonValue::PJsonValue(PStringView Value) : Storage(PString(Value))
{
}

PJsonValue PJsonValue::MakeArray()
{
    PJsonValue Result;
    Result.Storage = PArray<PJsonValue>();
    return Result;
}

PJsonValue PJsonValue::MakeObject()
{
    PJsonValue Result;
    Result.Storage = PArray<PJsonMember>();
    return Result;
}

PJsonType PJsonValue::GetType() const
{
    return static_cast<PJsonType>(Storage.index());
}

bool PJsonValue::IsNull() const
{
    return GetType() == PJsonType::Null;
}

bool PJsonValue::IsBool() const
{
    return GetType() == PJsonType::Bool;
}

bool PJsonValue::IsNumber() const
{
    return GetType() == PJsonType::Number;
}

bool PJsonValue::IsString() const
{
    return GetType() == PJsonType::String;
}

bool PJsonValue::IsArray() const
{
    return GetType() == PJsonType::Array;
}

bool PJsonValue::IsObject() const
{
    return GetType() == PJsonType::Object;
}

bool PJsonValue::GetBool(bool bDefault) const
{
    const bool* Value = std::get_if<bool>(&Storage);
    return Value ? *Value : bDefault;
}

double PJsonValue::GetNumber(double Default) const
{
    const double* Value = std::get_if<double>(&Storage);
    return Value ? *Value : Default;
}

int64 PJsonValue::GetInt(int64 Default) const
{
    // The range of int64. Converting a number outside of it is undefined.
    constexpr double Limit = 9223372036854775808.0;
    const double* Value = std::get_if<double>(&Storage);
    return Value && *Value >= -Limit && *Value < Limit ? static_cast<int64>(*Value) : Default;
}

PString PJsonValue::GetString(PStringView Default) const
{
    const PString* Value = std::get_if<PString>(&Storage);
    return Value ? *Value : PString(Default);
}

int32 PJsonValue::Num() const
{
    if (const PArray<PJsonValue>* Items = std::get_if<PArray<PJsonValue>>(&Storage))
    {
        return Items->Num();
    }
    const PArray<PJsonMember>* Members = std::get_if<PArray<PJsonMember>>(&Storage);
    return Members ? Members->Num() : 0;
}

const PJsonValue& PJsonValue::operator[](int32 Index) const
{
    PE_ASSERT(IsArray());
    return (*std::get_if<PArray<PJsonValue>>(&Storage))[Index];
}

void PJsonValue::Add(PJsonValue Value)
{
    PE_ASSERT(IsArray());
    std::get_if<PArray<PJsonValue>>(&Storage)->Add(std::move(Value));
}

const PJsonValue& PJsonValue::operator[](PStringView Key) const
{
    static const PJsonValue Null;
    const PJsonValue* Value = Find(Key);
    return Value ? *Value : Null;
}

bool PJsonValue::Contains(PStringView Key) const
{
    return Find(Key) != nullptr;
}

void PJsonValue::Set(PStringView Key, PJsonValue Value)
{
    PE_ASSERT(IsObject());
    PArray<PJsonMember>& Members = *std::get_if<PArray<PJsonMember>>(&Storage);
    for (PJsonMember& Member : Members)
    {
        if (Member.Key == Key)
        {
            Member.Value = std::move(Value);
            return;
        }
    }
    Members.Add(PJsonMember{PString(Key), std::move(Value)});
}

const PArray<PJsonMember>& PJsonValue::GetMembers() const
{
    PE_ASSERT(IsObject());
    return *std::get_if<PArray<PJsonMember>>(&Storage);
}

bool operator==(const PJsonValue& Left, const PJsonValue& Right)
{
    return Left.Storage == Right.Storage;
}

const PJsonValue* PJsonValue::Find(PStringView Key) const
{
    if (const PArray<PJsonMember>* Members = std::get_if<PArray<PJsonMember>>(&Storage))
    {
        for (const PJsonMember& Member : *Members)
        {
            if (Member.Key == Key)
            {
                return &Member.Value;
            }
        }
    }
    return nullptr;
}

PResult<PJsonValue> PJson::Parse(PStringView Text)
{
    simdjson::dom::parser Parser;
    simdjson::dom::element Root;
    simdjson::error_code Error = Parser.allocate(Text.Length(), MaxDepth);
    if (!Error)
    {
        Error = Parser.parse(Text.GetData(), Text.Length()).get(Root);
    }
    if (Error)
    {
        return PError{simdjson::error_message(Error)};
    }
    return Convert(Root);
}

PString PJson::Write(const PJsonValue& Value)
{
    simdjson::builder::string_builder Builder;
    AppendValue(Builder, Value, 0);
    Builder.append('\n');

    std::string_view Text;
    PE_VERIFY(Builder.view().get(Text) == simdjson::SUCCESS);
    return PString(ToView(Text));
}

PResult<PJsonValue> PJson::Load(const PPath& Path)
{
    const PResult<PString> Text = PFileSystem::ReadText(Path);
    if (!Text.IsOk())
    {
        // This message has the path.
        return PError{Text.GetError()};
    }

    PResult<PJsonValue> Value = Parse(Text.GetValue());
    if (!Value.IsOk())
    {
        return PError{PString::Format("{}: {}", Path, Value.GetError())};
    }
    return Value;
}

PResult<void> PJson::Save(const PPath& Path, const PJsonValue& Value)
{
    return PFileSystem::WriteText(Path, Write(Value));
}
