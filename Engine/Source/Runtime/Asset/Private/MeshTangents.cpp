#include "Asset/MeshData.h"
#include "Core/Assert.h"

#include <mikktspace.h>

namespace
{
class PTangentBuilder
{
public:
    PTangentBuilder(PMeshData& InMesh, int32 InFirstVertex, int32 InFirstIndex)
        : Mesh(InMesh),
          FirstVertex(InFirstVertex),
          FirstIndex(InFirstIndex)
    {
    }

    void Build()
    {
        Corners.SetNum(Mesh.Indices.Num() - FirstIndex);
        SMikkTSpaceInterface Callbacks = {};
        Callbacks.m_getNumFaces = GetFaceCount;
        Callbacks.m_getNumVerticesOfFace = GetFaceVertexCount;
        Callbacks.m_getPosition = GetPosition;
        Callbacks.m_getNormal = GetNormal;
        Callbacks.m_getTexCoord = GetTexCoord;
        Callbacks.m_setTSpaceBasic = SetTangent;
        SMikkTSpaceContext Context = {&Callbacks, this};

        // Only fails if it runs out of memory.
        PE_VERIFY(genTangSpaceDefault(&Context));
        AssignToVertices();
    }

private:
    static PTangentBuilder& Get(const SMikkTSpaceContext* Context)
    {
        return *static_cast<PTangentBuilder*>(Context->m_pUserData);
    }

    static int32 GetVertex(const SMikkTSpaceContext* Context, int32 Face, int32 Corner)
    {
        const PTangentBuilder& Builder = Get(Context);
        return static_cast<int32>(Builder.Mesh.Indices[Builder.FirstIndex + Face * 3 + Corner]);
    }

    static int GetFaceCount(const SMikkTSpaceContext* Context)
    {
        return Get(Context).Corners.Num() / 3;
    }

    static int GetFaceVertexCount(const SMikkTSpaceContext*, int)
    {
        return 3;
    }

    static void GetPosition(const SMikkTSpaceContext* Context, float Out[], int Face, int Corner)
    {
        const PVector3& Position = Get(Context).Mesh.Positions[GetVertex(Context, Face, Corner)];
        Out[0] = Position.X;
        Out[1] = Position.Y;
        Out[2] = Position.Z;
    }

    static void GetNormal(const SMikkTSpaceContext* Context, float Out[], int Face, int Corner)
    {
        const PVector3& Normal = Get(Context).Mesh.Normals[GetVertex(Context, Face, Corner)];
        Out[0] = Normal.X;
        Out[1] = Normal.Y;
        Out[2] = Normal.Z;
    }

    // Green of normal maps is towards the top of the texture, but V goes down.
    static void GetTexCoord(const SMikkTSpaceContext* Context, float Out[], int Face, int Corner)
    {
        const PVector2& TexCoord = Get(Context).Mesh.TexCoords[GetVertex(Context, Face, Corner)];
        Out[0] = TexCoord.X;
        Out[1] = 1.0f - TexCoord.Y;
    }

    static void SetTangent(const SMikkTSpaceContext* Context, const float Tangent[], float Sign, int Face, int Corner)
    {
        Get(Context).Corners[Face * 3 + Corner] = {Tangent[0], Tangent[1], Tangent[2], Sign};
    }

    void AssignToVertices()
    {
        // For each vertex, the next copy of it.
        constexpr int32 NoTangent = -2;
        constexpr int32 LastCopy = -1;
        PArray<int32> NextCopy;
        NextCopy.Reserve(Mesh.Positions.Num() - FirstVertex);
        for (int32 Vertex = FirstVertex; Vertex < Mesh.Positions.Num(); ++Vertex)
        {
            NextCopy.Add(NoTangent);
        }
        Mesh.Tangents.SetNum(Mesh.Positions.Num());

        for (int32 Corner = 0; Corner < Corners.Num(); ++Corner)
        {
            const PVector4& Tangent = Corners[Corner];
            int32 Vertex = static_cast<int32>(Mesh.Indices[FirstIndex + Corner]);
            if (NextCopy[Vertex - FirstVertex] == NoTangent)
            {
                Mesh.Tangents[Vertex] = Tangent;
                NextCopy[Vertex - FirstVertex] = LastCopy;
                continue;
            }
            while (!(Mesh.Tangents[Vertex] == Tangent))
            {
                const int32 Next = NextCopy[Vertex - FirstVertex];
                if (Next == LastCopy)
                {
                    const int32 Copy = AddCopy(Vertex, Tangent);
                    NextCopy[Vertex - FirstVertex] = Copy;
                    NextCopy.Add(LastCopy);
                    Vertex = Copy;
                    break;
                }
                Vertex = Next;
            }
            Mesh.Indices[FirstIndex + Corner] = static_cast<uint32>(Vertex);
        }
    }

    int32 AddCopy(int32 Vertex, const PVector4& Tangent)
    {
        Mesh.Normals.Add(Mesh.Normals[Vertex]);
        Mesh.Tangents.Add(Tangent);
        Mesh.TexCoords.Add(Mesh.TexCoords[Vertex]);
        if (!Mesh.Colors.IsEmpty())
        {
            Mesh.Colors.Add(Mesh.Colors[Vertex]);
        }
        if (!Mesh.SkinVertices.IsEmpty())
        {
            Mesh.SkinVertices.Add(Mesh.SkinVertices[Vertex]);
        }
        for (PMeshMorphTarget& Target : Mesh.MorphTargets)
        {
            Target.PositionDeltas.Add(Target.PositionDeltas[Vertex]);
            if (!Target.NormalDeltas.IsEmpty())
            {
                Target.NormalDeltas.Add(Target.NormalDeltas[Vertex]);
            }
        }
        return Mesh.Positions.Add(Mesh.Positions[Vertex]);
    }

    PMeshData& Mesh;
    int32 FirstVertex = 0;
    int32 FirstIndex = 0;

    // The tangent of each index.
    PArray<PVector4> Corners;
};
}

void PMeshData::ComputeTangents(int32 FirstVertex, int32 FirstIndex)
{
    if (TexCoords.IsEmpty() || FirstIndex == Indices.Num())
    {
        return;
    }
    PTangentBuilder(*this, FirstVertex, FirstIndex).Build();
}
