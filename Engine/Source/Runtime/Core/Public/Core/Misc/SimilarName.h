#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"

// Finds what the user meant by a name that does not exist.
class PSimilarName
{
public:
    // The candidate that needs the fewest edits, ignoring the case. Empty if all need more than half of the length of
    // Name.
    static PString Find(PStringView Name, const PArray<PString>& Candidates);

    // Such as ". Did you mean 'SceneColor'?". Empty if Find() finds nothing.
    static PString GetHint(PStringView Name, const PArray<PString>& Candidates);
};
