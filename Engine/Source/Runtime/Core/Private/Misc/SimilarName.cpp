#include "Core/Misc/SimilarName.h"

#include <algorithm>

namespace
{
char ToLower(char Character)
{
    return Character >= 'A' && Character <= 'Z' ? static_cast<char>(Character - 'A' + 'a') : Character;
}

// How many characters must be added, removed or replaced to make one text from the other.
int32 GetEditDistance(PStringView Left, PStringView Right)
{
    // Distances from the start of Left to every start of Right.
    PArray<int32> Row;
    for (int32 Column = 0; Column <= Right.Length(); ++Column)
    {
        Row.Add(Column);
    }
    for (int32 LeftIndex = 0; LeftIndex < Left.Length(); ++LeftIndex)
    {
        int32 Diagonal = Row[0];
        Row[0] = LeftIndex + 1;
        for (int32 RightIndex = 0; RightIndex < Right.Length(); ++RightIndex)
        {
            const int32 Replace = Diagonal + (ToLower(Left[LeftIndex]) == ToLower(Right[RightIndex]) ? 0 : 1);
            Diagonal = Row[RightIndex + 1];
            Row[RightIndex + 1] = std::min({Replace, Diagonal + 1, Row[RightIndex] + 1});
        }
    }
    return Row.Last();
}
}

PString PSimilarName::Find(PStringView Name, const PArray<PString>& Candidates)
{
    PString Best;
    int32 BestDistance = Name.Length() / 2 + 1;
    for (const PString& Candidate : Candidates)
    {
        const int32 Distance = GetEditDistance(Name, Candidate);
        if (Distance < BestDistance)
        {
            BestDistance = Distance;
            Best = Candidate;
        }
    }
    return Best;
}

PString PSimilarName::GetHint(PStringView Name, const PArray<PString>& Candidates)
{
    const PString Similar = Find(Name, Candidates);
    return Similar.IsEmpty() ? PString() : PString::Format(". Did you mean '{}'?", Similar);
}
