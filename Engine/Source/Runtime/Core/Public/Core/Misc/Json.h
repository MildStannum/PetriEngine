#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Path.h"
#include "Core/Result.h"

#include <variant>

enum class PJsonType : uint8
{
    Null,
    Bool,
    Number,
    String,
    Array,
    Object,
};

struct PJsonMember;

class PJsonValue
{
public:
    PJsonValue() = default;
    PJsonValue(bool bValue);
    PJsonValue(double Value);
    // Holds the shortest decimal that gives the same float back, so 0.1f is written as 0.1.
    PJsonValue(float Value);
    PJsonValue(int32 Value);
    // Exact up to 2^53. Store larger values as strings.
    PJsonValue(int64 Value);
    PJsonValue(const char* Value);
    PJsonValue(PStringView Value);

    static PJsonValue MakeArray();
    static PJsonValue MakeObject();

    PJsonType GetType() const;
    bool IsNull() const;
    bool IsBool() const;
    bool IsNumber() const;
    bool IsString() const;
    bool IsArray() const;
    bool IsObject() const;

    // These return Default when the type differs.
    bool GetBool(bool bDefault = false) const;
    double GetNumber(double Default = 0.0) const;
    // Truncates toward zero. Also returns Default when the number does not fit.
    int64 GetInt(int64 Default = 0) const;
    PString GetString(PStringView Default = PStringView()) const;

    // The number of array items or object members, and 0 for the other types.
    int32 Num() const;

    // Array only.
    const PJsonValue& operator[](int32 Index) const;
    void Add(PJsonValue Value);

    // Returns a null value when the key is missing or this is not an object, so lookups can be chained.
    const PJsonValue& operator[](PStringView Key) const;
    bool Contains(PStringView Key) const;

    // Object only. Replacing a value keeps its place.
    void Set(PStringView Key, PJsonValue Value);
    const PArray<PJsonMember>& GetMembers() const;

    // The order of the members counts.
    friend bool operator==(const PJsonValue& Left, const PJsonValue& Right);

private:
    const PJsonValue* Find(PStringView Key) const;

    // In the order of PJsonType.
    std::variant<std::monostate, bool, double, PString, PArray<PJsonValue>, PArray<PJsonMember>> Storage;
};

struct PJsonMember
{
    PString Key;
    PJsonValue Value;

    friend bool operator==(const PJsonMember&, const PJsonMember&) = default;
};

class PJson
{
public:
    // Accepts standard JSON only. The last one of duplicate keys wins.
    static PResult<PJsonValue> Parse(PStringView Text);

    // Indented text that ends with a line break. NaN and infinity become null.
    static PString Write(const PJsonValue& Value);

    static PResult<PJsonValue> Load(const PPath& Path);
    static PResult<void> Save(const PPath& Path, const PJsonValue& Value);
};
