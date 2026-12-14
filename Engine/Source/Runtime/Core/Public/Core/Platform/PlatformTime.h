#pragma once

class PPlatformTime
{
public:
    // Seconds since an unspecified start. Only differences are meaningful.
    static double GetSeconds();

    // Since Windows started this process, before the first code of the program.
    static double GetSecondsSinceProcessStart();
};
