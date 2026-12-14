#include "EditorHistory.h"

#include "Core/Assert.h"
#include "Core/Math/Math.h"
#include "Core/Result.h"
#include "EditorLog.h"
#include "Launch/Engine.h"
#include "Scene/Scene.h"
#include "Scene/SceneFile.h"

#include <utility>

namespace
{
constexpr int32 MaxEditCount = 100;

// Current with the difference between From and To. The rest can have changed outside of the edits, such as the place of
// a camera that flew on.
PJsonValue Merge(const PJsonValue& Current, const PJsonValue& From, const PJsonValue& To)
{
    if (!Current.IsObject() || !From.IsObject() || !To.IsObject())
    {
        return To;
    }
    PJsonValue Result = PJsonValue::MakeObject();
    for (const PJsonMember& Member : Current.GetMembers())
    {
        if (From[Member.Key] == To[Member.Key])
        {
            Result.Set(Member.Key, Member.Value);
        }
        else if (To.Contains(Member.Key))
        {
            Result.Set(Member.Key, Merge(Member.Value, From[Member.Key], To[Member.Key]));
        }
    }
    for (const PJsonMember& Member : To.GetMembers())
    {
        if (!Current.Contains(Member.Key) && From[Member.Key] != Member.Value)
        {
            Result.Set(Member.Key, Member.Value);
        }
    }
    return Result;
}

// The entity and its descendants, in the order of PSceneFile::Write().
void GatherTree(const PScene& Scene, PEntityHandle Entity, PArray<PEntityHandle>& OutEntities)
{
    OutEntities.Add(Entity);
    for (const PEntityHandle Child : Scene.GetChildren(Entity))
    {
        GatherTree(Scene, Child, OutEntities);
    }
}

const PArray<PEntityHandle>& GetSiblings(const PScene& Scene, PEntityHandle Parent)
{
    return Parent.IsValid() ? Scene.GetChildren(Parent) : Scene.GetRootEntities();
}

void MarkModified(PEngine& Engine, PEntityHandle Entity)
{
    if (!Engine.IsPlaying() && !Engine.GetScene().IsTransient(Entity))
    {
        Engine.MarkSceneModified();
    }
}
}

void PEditorHistory::OpenEdit(PEngine& Engine, PEntityHandle Entity, PStringView Name)
{
    if (Engine.IsPlaying())
    {
        return;
    }
    const int32 Number = FindOrAddNumber(Entity);
    if (bOpen && Open.Entity != Number)
    {
        CloseEdit(Engine);
    }
    if (!bOpen)
    {
        Open = PEdit();
        Open.Name = PString(Name);
        Open.Entity = Number;
        Open.Before = PSceneFile::WriteEntity(Engine.GetScene(), Engine.GetAssetRegistry(), Entity);
        bOpen = true;
    }
    MarkModified(Engine, Entity);
}

void PEditorHistory::CloseEdit(PEngine& Engine)
{
    if (!std::exchange(bOpen, false))
    {
        return;
    }
    const PEntityHandle Entity = GetEntity(Open.Entity);
    if (!Engine.GetScene().IsAlive(Entity))
    {
        return;
    }
    Open.After = PSceneFile::WriteEntity(Engine.GetScene(), Engine.GetAssetRegistry(), Entity);
    if (Open.Before != Open.After)
    {
        Add(std::move(Open));
    }
}

void PEditorHistory::AddCreated(PEngine& Engine, PEntityHandle Entity, PStringView Name)
{
    if (Engine.IsPlaying())
    {
        return;
    }
    CloseEdit(Engine);
    MarkModified(Engine, Entity);
    PEdit Edit;
    Edit.Type = PEditType::Create;
    Edit.Name = PString(Name);
    Edit.Entity = FindOrAddNumber(Entity);
    Add(std::move(Edit));
}

bool PEditorHistory::CanDestroy(PEngine& Engine, PEntityHandle Entity)
{
    const PScene& Scene = Engine.GetScene();
    const PEntityHandle Camera = Engine.GetViewCamera();
    return !Scene.IsAlive(Camera) || (Camera != Entity && !Scene.IsDescendantOf(Camera, Entity));
}

void PEditorHistory::Destroy(PEngine& Engine, PEntityHandle Entity, PStringView Name)
{
    if (Engine.IsPlaying())
    {
        Engine.GetScene().DestroyEntity(Entity);
        return;
    }
    CloseEdit(Engine);
    PEdit Edit;
    Edit.Type = PEditType::Destroy;
    Edit.Name = PString(Name);
    Edit.Entity = FindOrAddNumber(Entity);
    PE_VERIFY(DestroyTree(Engine, Edit));
    Add(std::move(Edit));
}

void PEditorHistory::SetParent(PEngine& Engine, PEntityHandle Entity, PEntityHandle NewParent, PStringView Name)
{
    if (Engine.IsPlaying())
    {
        Engine.GetScene().SetParent(Entity, NewParent);
        return;
    }
    CloseEdit(Engine);
    PEdit Edit;
    Edit.Type = PEditType::Parent;
    Edit.Name = PString(Name);
    Edit.Entity = FindOrAddNumber(Entity);
    Edit.OldPlace = GetPlace(Engine, Entity);
    Edit.NewPlace.Parent = FindOrAddNumber(NewParent);
    Edit.NewPlace.Index = GetSiblings(Engine.GetScene(), NewParent).Num();
    if (Edit.NewPlace.Parent == Edit.OldPlace.Parent)
    {
        --Edit.NewPlace.Index;
    }
    if (Edit.NewPlace != Edit.OldPlace)
    {
        PE_VERIFY(ApplyPlace(Engine, Edit.Entity, Edit.NewPlace));
        Add(std::move(Edit));
    }
}

const PString* PEditorHistory::GetUndoName() const
{
    return Undos.IsEmpty() ? nullptr : &Undos.Last().Name;
}

const PString* PEditorHistory::GetRedoName() const
{
    return Redos.IsEmpty() ? nullptr : &Redos.Last().Name;
}

PEditorHistory::PStepResult PEditorHistory::Undo(PEngine& Engine)
{
    CloseEdit(Engine);
    return Step(Engine, Undos, Redos, false);
}

PEditorHistory::PStepResult PEditorHistory::Redo(PEngine& Engine)
{
    CloseEdit(Engine);
    return Step(Engine, Redos, Undos, true);
}

void PEditorHistory::Clear()
{
    Undos.Clear();
    Redos.Clear();
    Open = PEdit();
    bOpen = false;
    Entities.Clear();
    EntityNumbers.Clear();
}

void PEditorHistory::Add(PEdit Edit)
{
    Redos.Clear();
    if (Undos.Num() == MaxEditCount)
    {
        Undos.RemoveAt(0);
    }
    Undos.Add(std::move(Edit));
}

PEditorHistory::PStepResult PEditorHistory::Step(PEngine& Engine, PArray<PEdit>& From, PArray<PEdit>& To, bool bForward)
{
    PStepResult Result;
    if (From.IsEmpty())
    {
        return Result;
    }
    PEdit Edit = From.Pop();
    if (!Apply(Engine, Edit, bForward))
    {
        PE_LOG(
            LogEditor,
            Warning,
            "Cannot {} \"{}\", because the scene was changed outside of the editor",
            bForward ? "redo" : "undo",
            Edit.Name);
        return Result;
    }
    Result.Entity = GetEntity(Edit.Entity);
    if (!Engine.GetScene().IsAlive(Result.Entity))
    {
        Result.Entity = PEntityHandle();
    }
    Result.bEntitiesChanged = Edit.Type == PEditType::Create || Edit.Type == PEditType::Destroy;
    To.Add(std::move(Edit));
    return Result;
}

bool PEditorHistory::Apply(PEngine& Engine, PEdit& Edit, bool bForward)
{
    switch (Edit.Type)
    {
        case PEditType::Values:
            return ApplyValues(Engine, Edit, bForward);
        case PEditType::Parent:
            return ApplyPlace(Engine, Edit.Entity, bForward ? Edit.NewPlace : Edit.OldPlace);
        case PEditType::Create:
            return bForward ? CreateTree(Engine, Edit) : DestroyTree(Engine, Edit);
        case PEditType::Destroy:
            return bForward ? DestroyTree(Engine, Edit) : CreateTree(Engine, Edit);
    }
    return false;
}

bool PEditorHistory::ApplyValues(PEngine& Engine, const PEdit& Edit, bool bForward) const
{
    PScene& Scene = Engine.GetScene();
    const PEntityHandle Entity = GetEntity(Edit.Entity);
    if (!Scene.IsAlive(Entity))
    {
        return false;
    }
    const PAssetRegistry& Registry = Engine.GetAssetRegistry();
    const PJsonValue Current = PSceneFile::WriteEntity(Scene, Registry, Entity);
    const PJsonValue& From = bForward ? Edit.Before : Edit.After;
    const PJsonValue& To = bForward ? Edit.After : Edit.Before;
    PSceneFile::ApplyEntity(Scene, Registry, Entity, Merge(Current, From, To));
    MarkModified(Engine, Entity);
    return true;
}

bool PEditorHistory::ApplyPlace(PEngine& Engine, int32 Number, const PPlace& Place) const
{
    PScene& Scene = Engine.GetScene();
    const PEntityHandle Entity = GetEntity(Number);
    const PEntityHandle Parent = GetEntity(Place.Parent);
    if (!Scene.IsAlive(Entity) ||
        (Parent.IsValid() && (!Scene.IsAlive(Parent) || Parent == Entity || Scene.IsDescendantOf(Parent, Entity))))
    {
        return false;
    }

    // A scene file changes if it has the entity before or after.
    MarkModified(Engine, Entity);
    const int32 OtherCount = GetSiblings(Scene, Parent).Num() - (Scene.GetParent(Entity) == Parent ? 1 : 0);
    Scene.SetParent(Entity, Parent, PMath::Min(Place.Index, OtherCount));
    MarkModified(Engine, Entity);
    return true;
}

bool PEditorHistory::CreateTree(PEngine& Engine, PEdit& Edit)
{
    PScene& Scene = Engine.GetScene();
    const PEntityHandle Parent = GetEntity(Edit.TreePlace.Parent);
    if (Parent.IsValid() && !Scene.IsAlive(Parent))
    {
        return false;
    }
    const PResult<PArray<PEntityHandle>> Roots = PSceneFile::Read(Scene, Engine.GetAssetRegistry(), Edit.Tree, Parent);
    PE_ASSERT(Roots.IsOk());
    const PEntityHandle Root = Roots.GetValue()[0];
    const int32 OtherCount = GetSiblings(Scene, Parent).Num() - 1;
    Scene.SetParent(Root, Parent, PMath::Min(Edit.TreePlace.Index, OtherCount));

    PArray<PEntityHandle> Tree;
    GatherTree(Scene, Root, Tree);
    PE_ASSERT(Tree.Num() == Edit.Numbers.Num());
    for (int32 Index = 0; Index < Tree.Num(); ++Index)
    {
        const int32 Number = Edit.Numbers[Index];
        if (Number != IndexNone)
        {
            Entities[Number] = Tree[Index];
            EntityNumbers.Add(Tree[Index], Number);
        }
    }
    Edit.Tree = PJsonValue();
    Edit.Numbers = PArray<int32>();
    MarkModified(Engine, Root);
    return true;
}

bool PEditorHistory::DestroyTree(PEngine& Engine, PEdit& Edit)
{
    PScene& Scene = Engine.GetScene();
    const PEntityHandle Root = GetEntity(Edit.Entity);
    if (!Scene.IsAlive(Root) || !CanDestroy(Engine, Root))
    {
        return false;
    }
    MarkModified(Engine, Root);
    Edit.Tree = PSceneFile::Write(Scene, Engine.GetAssetRegistry(), {Root}, true);
    Edit.TreePlace = GetPlace(Engine, Root);

    PArray<PEntityHandle> Tree;
    GatherTree(Scene, Root, Tree);
    for (const PEntityHandle Entity : Tree)
    {
        const int32* Number = EntityNumbers.Find(Entity);
        Edit.Numbers.Add(Number ? *Number : IndexNone);
        EntityNumbers.Remove(Entity);
    }
    Scene.DestroyEntity(Root);
    return true;
}

int32 PEditorHistory::FindOrAddNumber(PEntityHandle Entity)
{
    if (!Entity.IsValid())
    {
        return IndexNone;
    }
    if (const int32* Number = EntityNumbers.Find(Entity))
    {
        return *Number;
    }
    const int32 Number = Entities.Add(Entity);
    EntityNumbers.Add(Entity, Number);
    return Number;
}

PEntityHandle PEditorHistory::GetEntity(int32 Number) const
{
    return Number != IndexNone ? Entities[Number] : PEntityHandle();
}

PEditorHistory::PPlace PEditorHistory::GetPlace(PEngine& Engine, PEntityHandle Entity)
{
    const PScene& Scene = Engine.GetScene();
    const PEntityHandle Parent = Scene.GetParent(Entity);
    return {FindOrAddNumber(Parent), GetSiblings(Scene, Parent).IndexOf(Entity)};
}
