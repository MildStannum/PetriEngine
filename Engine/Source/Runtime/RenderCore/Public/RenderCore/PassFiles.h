#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Name.h"
#include "Core/Misc/Path.h"
#include "Core/Platform/FileWatcher.h"
#include "RenderCore/RenderGraphPool.h"
#include "RenderCore/ShaderLibrary.h"

class PJsonValue;
class PRenderExtensions;
class PRenderGraph;
class PRenderGraphContext;
class PShaderParameters;

struct PPassFileInfo
{
    // The file name without the extension.
    PName Name;

    // Relative to the shader directory of the project.
    PString Path;
    PRenderGraphPassType Type = PRenderGraphPassType::Fullscreen;
    PName Hook;
    int32 Order = 0;

    // Empty if the file is valid.
    PString Error;
};

// Adds the passes that the .ppass files of the project describe to the hooks they name. The shader of a pass gets the
// values it declares in the constant buffer b0, such as SceneColorIndex and Time, and can read the frame and the view
// constants.
// Not thread-safe.
class PPassFiles
{
public:
    // Editors change a file several times for one save.
    static constexpr double SettleSeconds = 0.1;

    // All must outlive it. Reads the files.
    PPassFiles(PShaderLibrary& InShaderLibrary, PShaderParameters& InParameters, PRenderExtensions& InExtensions);
    ~PPassFiles();

    PPassFiles(const PPassFiles&) = delete;
    PPassFiles& operator=(const PPassFiles&) = delete;

    // Call once per frame before the graph is built. Reads the files again after one of them changed,
    // and returns true if it did.
    bool Tick(double TimeSeconds, double DeltaSeconds);

    // In the order of their paths.
    const PArray<PPassFileInfo>& GetFiles() const;

private:
    enum class PValueType : uint8
    {
        TextureIndex,
        TextureWriteIndex,
        Time,
        DeltaTime,
        FrameIndex,
        ParameterIndex,
    };

    // A value that the shader of a pass can ask for.
    struct PValue
    {
        PString VariableName;
        PValueType Type = PValueType::Time;

        // Only for indices.
        PName Texture;
    };

    // A value that the shader asks for.
    struct PBinding
    {
        PValueType Type = PValueType::Time;
        PName Texture;

        // Position in the draw constants.
        int32 ConstantIndex = 0;
    };

    // A value for a parameter of the shader.
    struct PParameterValue
    {
        PString Name;
        PArray<double> Components;

        friend bool operator==(const PParameterValue&, const PParameterValue&) = default;
    };

    struct PFilePass
    {
        // Index into Files.
        int32 FileIndex = 0;
        PShaderHandle Shader;
        PArray<PName> Reads;
        PArray<PName> Writes;
        PArray<PName> ReadWrites;
        PArray<PParameterValue> ParameterValues;

        // Of the shader with this version.
        uint32 ShaderVersion = 0;
        PArray<PBinding> Bindings;
        int32 GroupSizeX = 1;
        int32 GroupSizeY = 1;
    };

    // Returns true if a pass file changed since the last call.
    bool CollectChanges();
    void ReadFiles();
    void ReleaseShaders();

    // Sets the values of each shader whose values differ from those of the old passes, and keeps the others, which may
    // have been dragged.
    void SetParameters(const PArray<PUniquePtr<PFilePass>>& NewPasses);

    // These return the error, or an empty text.
    static PString ParseFile(const PPath& Path, PPassFileInfo& OutInfo, PShaderDesc& OutShader, PFilePass& OutPass);
    static PString ParseParameters(const PJsonValue& Json, PFilePass& OutPass);
    static PString ParseTextures(const PJsonValue& Json, const PPassFileInfo& Info, PFilePass& OutPass);
    PString FindBindings(const PShaderReflection& Reflection, PFilePass& Pass) const;
    PString GetMissingValueError(PStringView Variable, const PArray<PString>& ValueNames, const PFilePass& Pass) const;

    // Matches the variables of the shader with their values, if the shader changed.
    void UpdateBindings(PFilePass& Pass);
    PArray<PValue> GetValues(const PFilePass& Pass) const;

    void AddPass(PRenderGraph& Graph, const PFilePass& Pass) const;
    void RunPass(PRenderGraphContext& Context, const PFilePass& Pass) const;

    PShaderLibrary& ShaderLibrary;
    PShaderParameters& Parameters;
    PRenderExtensions& Extensions;
    PPath Directory;
    PFileWatcher Watcher;
    bool bChanged = false;
    double LastChangeSeconds = 0.0;

    PArray<PPassFileInfo> Files;

    // Only of the files that could be read. The hooks keep pointers to them.
    PArray<PUniquePtr<PFilePass>> Passes;

    // Of this frame.
    float Time = 0.0f;
    float DeltaTime = 0.0f;
    uint32 FrameIndex = 0;
    bool bFirstFrame = true;
};
