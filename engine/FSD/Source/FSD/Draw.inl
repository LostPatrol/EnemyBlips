// Cache the local scanner, including on a guest with several remote scanner items.
UK2Node_IfThenElse* MapOpen(UEdGraph* G, FPin Exec)
{
    auto* ScannerClass = ATerrainScannerItem::StaticClass();
    auto* Local = Out(Call(G, UGameplayStatics::StaticClass(), TEXT("GetPlayerPawn")));
    auto* Scanner = Read(G, TEXT("Scanner"));
    auto* Cached = Branch(G, Exec, Valid(G, Scanner));
    auto* Find = Call(G, UGameplayStatics::StaticClass(), TEXT("GetAllActorsOfClass"), Else(Cached));
    ClassPin(Find, TEXT("ActorClass"), ScannerClass);
    auto* Loop = Each(G, Then(Find), Pin(Find, TEXT("OutActors")));
    auto* Item = Cast(G, Pin(Loop, TEXT("Array Element")), ScannerClass);
    auto* Owner = Out(Call(G, AActor::StaticClass(), TEXT("GetOwner"), nullptr, Item));
    auto* OurItem = Branch(G, Pin(Loop, TEXT("LoopBody")), Math(G, TEXT("EqualEqual_ObjectObject"), Owner, Local));
    Store(G, Then(OurItem), TEXT("Scanner"), Item);
    return Branch(G, Then(Cached), Read(G, TEXT("IsLookingAtMap"), ScannerClass, Scanner));
}

void Visible(UEdGraph* G, FPin Exec, FPin Blip, bool Show)
{
    if (!Show && !AdaptiveMode)
    {
        auto* Detach = Call(G,USceneComponent::StaticClass(),TEXT("K2_DetachFromComponent"),Exec,Blip);
        Pin(Detach,TEXT("bCallModify"))->DefaultValue = TEXT("false");
        Exec = Then(Detach);
    }
    auto* Active = Branch(G, Exec, Read(G, TEXT("bVisibleOnScanner"), UTerrainScannerStaticMesh::StaticClass(), Blip));
    auto* Toggle = Call(G, UTerrainScannerStaticMesh::StaticClass(), TEXT("SetVisibleOnScanner"),
        Show ? Else(Active) : Then(Active), Blip);
    Pin(Toggle, TEXT("InShowOnScanner"))->DefaultValue = Show ? TEXT("true") : TEXT("false");
}


FPin Length(UEdGraph* G, const TCHAR* Key)
{
    return Out(ArrayCall(G, TEXT("Array_Length"), Key));
}

UK2Node_MacroInstance* Range(UEdGraph* G, FPin Exec, FPin First, FPin End)
{
    auto* Library = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
    auto** Macro = Library->MacroGraphs.FindByPredicate([](UEdGraph* M){ return M->GetFName() == TEXT("ForLoop"); });
    check(Macro);
    auto* Loop = Node<UK2Node_MacroInstance>(G);
    Loop->SetMacroGraph(*Macro);
    Loop->AllocateDefaultPins();
    Wire(Exec, Loop, TEXT("execute"));
    Wire(First, Loop, TEXT("FirstIndex"));
    Wire(Math(G,TEXT("Subtract_IntInt"),End,nullptr,TEXT("1")), Loop, TEXT("LastIndex"));
    return Loop;
}

FPin At(UEdGraph* G, const TCHAR* Key, FPin Index)
{
    auto* Get = ArrayCall(G, TEXT("Array_Get"), Key);
    Wire(Index, Get, TEXT("Index"));
    return Pin(Get, TEXT("Item"));
}

UK2Node_ExecutionSequence* Sequence(UEdGraph* G, FPin Exec);
#include "Style.inl"

FPin Constant(UEdGraph* G, const TCHAR* Value)
{
    auto* Literal = Call(G, UKismetSystemLibrary::StaticClass(), TEXT("MakeLiteralInt"));
    Pin(Literal,TEXT("Value"))->DefaultValue = Value;
    return Out(Literal);
}

UK2Node_ExecutionSequence* Sequence(UEdGraph* G, FPin Exec)
{
    auto* Seq = Node<UK2Node_ExecutionSequence>(G);
    Seq->AllocateDefaultPins();
    Wire(Exec,Seq,TEXT("execute"));
    return Seq;
}

// A new snapshot may enumerate the same pawns in an entirely different order.
// Keep components paired with their owners. Only the tail of the dense pool is free.
FPin Reconcile(UEdGraph* G, FPin Exec)
{
    auto* Fresh = Read(G,TEXT("Incoming"));
    auto* Clear = Call(G,UBlueprintSetLibrary::StaticClass(),TEXT("Set_Clear"),Exec);
    Wire(Fresh,Clear,TEXT("TargetSet"));
    auto* Load = Call(G,UBlueprintSetLibrary::StaticClass(),TEXT("Set_AddItems"),Then(Clear));
    Wire(Fresh,Load,TEXT("TargetSet"));
    Wire(Read(G,TEXT("Pending")),Load,TEXT("NewItems"));

    // Walk backwards over the original length. A tail moved into a hole was
    // already matched, so it must not be consumed from Incoming a second time.
    auto* Saved = Store(G,Then(Load),TEXT("OldCount"),Length(G,TEXT("Targets")));
    auto* Count = Read(G,TEXT("OldCount"));
    auto* Loop = Range(G,Saved,Constant(G,TEXT("0")),Count);
    auto* Last = Math(G,TEXT("Subtract_IntInt"),Count,nullptr,TEXT("1"));
    auto* I = Math(G,TEXT("Subtract_IntInt"),Last,Pin(Loop,TEXT("Index")));
    auto* Tail = Math(G,TEXT("Subtract_IntInt"),Length(G,TEXT("Targets")),nullptr,TEXT("1"));
    auto* Match = Call(G,UBlueprintSetLibrary::StaticClass(),TEXT("Set_Remove"),Pin(Loop,TEXT("LoopBody")));
    Wire(Fresh,Match,TEXT("TargetSet"));
    Wire(At(G,TEXT("Targets"),I),Match,TEXT("Item"));
    auto* Kept = Branch(G,Then(Match),Out(Match));
    auto* Drop = Sequence(G,Else(Kept));
    auto* HasSlot = Branch(G,Drop->GetThenPinGivenIndex(0),Math(G,TEXT("Less_IntInt"),I,Length(G,TEXT("Pool"))));
    auto* Release = Sequence(G,Then(HasSlot));
    Visible(G,Release->GetThenPinGivenIndex(0),At(G,TEXT("Pool"),I),false);
    auto* Forget = ArrayCall(G,TEXT("Array_Set"),TEXT("Bound"),Release->GetThenPinGivenIndex(1));
    Wire(I,Forget,TEXT("Index"));

    auto Swap = [&](FPin Start, const TCHAR* Key) {
        auto* Exchange = ArrayCall(G,TEXT("Array_Swap"),Key,Start);
        Wire(I,Exchange,TEXT("FirstIndex"));
        Wire(Tail,Exchange,TEXT("SecondIndex"));
        return Then(Exchange);
    };
    // A cold open can have more targets than allocated slots.
    auto* Allocated = Branch(G,Then(Forget),Math(G,TEXT("Less_IntInt"),Tail,Length(G,TEXT("Pool"))));
    auto* Shift = Swap(Then(Allocated),TEXT("Pool"));
    Shift = Swap(Shift,TEXT("Bound"));
    Swap(Shift,TEXT("EliteFlags"));
    auto* Remove = ArrayCall(G,TEXT("Array_Remove"),TEXT("Targets"),Swap(Drop->GetThenPinGivenIndex(1),TEXT("Targets")));
    Wire(Tail,Remove,TEXT("IndexToRemove"));

    auto* Newcomers = Call(G,UBlueprintSetLibrary::StaticClass(),TEXT("Set_ToArray"),Pin(Loop,TEXT("Completed")));
    Wire(Fresh,Newcomers,TEXT("A"));
    auto* Append = ArrayCall(G,TEXT("Array_Append"),TEXT("Targets"),Then(Newcomers));
    Wire(Pin(Newcomers,TEXT("Result")),Append,TEXT("SourceArray"));
    return Then(Append);
}

// Filter a snapshot in slices. Only publish complete lists to the position loop.
void Collect(UEdGraph* G, FPin Exec, FPin Clock, const FPalette& Palette)
{
    auto* Seq = Sequence(G,Exec);
    auto* Offset = Read(G,TEXT("Offset"));
    auto* Idle = Branch(G,Seq->GetThenPinGivenIndex(0),Math(G,TEXT("EqualEqual_IntInt"),Offset,nullptr,TEXT("0")));
    auto* Due = Branch(G,Then(Idle),Math(G,TEXT("GreaterEqual_FloatFloat"),Clock,Read(G,TEXT("NextScan"))));
    auto* Schedule = Store(G,Then(Due),TEXT("NextScan"),Math(G,TEXT("Add_FloatFloat"),Clock,nullptr,TEXT("0.18")));
    auto* Find = Call(G,UGameplayStatics::StaticClass(),TEXT("GetAllActorsOfClass"),Schedule);
    ClassPin(Find,TEXT("ActorClass"),AFSDPawn::StaticClass());
    auto* Snapshot = Store(G,Then(Find),TEXT("Candidates"),Pin(Find,TEXT("OutActors")));
    auto* Clear = ArrayCall(G,TEXT("Array_Clear"),TEXT("Pending"),Snapshot);
    auto* Empty = Branch(G,Then(Clear),Math(G,TEXT("EqualEqual_IntInt"),Length(G,TEXT("Candidates")),nullptr,TEXT("0")));
    ArrayCall(G,TEXT("Array_Clear"),TEXT("Targets"),Then(Empty));

    auto* Count = Length(G,TEXT("Candidates"));
    auto* Work = Branch(G,Seq->GetThenPinGivenIndex(1),Math(G,TEXT("Greater_IntInt"),Count,nullptr,TEXT("0")));
    auto* End = Math(G,TEXT("Min"),Count,Math(G,TEXT("Add_IntInt"),Offset,nullptr,TEXT("256")));
    auto* Loop = Range(G,Then(Work),Offset,End);
    auto* Pawn = Cast(G,At(G,TEXT("Candidates"),Pin(Loop,TEXT("Index"))),AFSDPawn::StaticClass());
    auto* Exists = Branch(G,Pin(Loop,TEXT("LoopBody")),Valid(G,Pawn));
    auto* Attitude = Out(Call(G,AFSDPawn::StaticClass(),TEXT("GetAttitude"),nullptr,Pawn));
    auto* Accepted = Eligible(G,Then(Exists),Pawn,Attitude,Palette);
    auto* Health = Out(Call(G,AFSDPawn::StaticClass(),TEXT("GetHealthComponent"),nullptr,Pawn));
    auto* HasHealth = Branch(G,Accepted,Valid(G,Health));
    auto* Alive = Branch(G,Then(HasHealth),Out(Call(G,UHealthComponentBase::StaticClass(),TEXT("IsAlive"),nullptr,Health)));
    ArrayCall(G,TEXT("Array_Add"),TEXT("Pending"),Then(Alive),Pawn);
    auto* Done = Branch(G,Pin(Loop,TEXT("Completed")),Math(G,TEXT("GreaterEqual_IntInt"),End,Count));
    Store(G,Else(Done),TEXT("Offset"),End);
    auto* Publish = Reconcile(G,Then(Done));
    auto* Reset = ArrayCall(G,TEXT("Array_Clear"),TEXT("Candidates"),Publish);
    Store(G,Then(Reset),TEXT("Offset"),Constant(G,TEXT("0")));
}

// Bound new component registrations per slice, including on a cold open.
FPin GrowPool(UEdGraph* G, FPin Exec, FPin Desired, const TCHAR* Batch, UStaticMesh* Mesh)
{
    auto* Capacity = Length(G,TEXT("Pool"));
    auto* Limit = Math(G,TEXT("Min"),Desired,Math(G,TEXT("Add_IntInt"),Capacity,nullptr,Batch));
    auto* Ready = Store(G, Exec,TEXT("Limit"),Limit);
    auto* Grow = Range(G,Ready,Capacity,Read(G,TEXT("Limit")));
    AddBlip(G,Pin(Grow,TEXT("LoopBody")),Mesh);
    return Pin(Grow,TEXT("Completed"));
}

// An unopened scanner needs capacity only. Do not sample any world positions.
void Standby(UEdGraph* G, FPin Exec, UStaticMesh* Mesh)
{
    auto* Seq = Sequence(G,Exec);
    auto* Clock = Out(Call(G, UGameplayStatics::StaticClass(), TEXT("GetTimeSeconds")));
    auto* Due = Branch(G,Seq->GetThenPinGivenIndex(0),Math(G,TEXT("GreaterEqual_FloatFloat"),Clock,Read(G,TEXT("NextWarm"))));
    auto* Scheduled = Store(G,Then(Due),TEXT("NextWarm"),Math(G,TEXT("Add_FloatFloat"),Clock,nullptr,TEXT("0.5")));
    auto* Find = Call(G, UGameplayStatics::StaticClass(), TEXT("GetAllActorsOfClass"),Scheduled);
    ClassPin(Find,TEXT("ActorClass"),AFSDPawn::StaticClass());
    auto* Num = Call<UK2Node_CallArrayFunction>(G,UKismetArrayLibrary::StaticClass(),TEXT("Array_Length"));
    Wire(Pin(Find,TEXT("OutActors")),Num,TEXT("TargetArray"));
    Store(G,Then(Find),TEXT("Reserve"),Math(G,TEXT("Add_IntInt"),Out(Num),nullptr,TEXT("32")));
    auto* Available = GrowPool(G,Seq->GetThenPinGivenIndex(1),Read(G,TEXT("Reserve")),TEXT("12"),Mesh);
    auto* From = Math(G,TEXT("Max"),Math(G,TEXT("Subtract_IntInt"),Read(G,TEXT("Active")),nullptr,TEXT("64")),nullptr,TEXT("0"));
    auto* Hide = Range(G,Available,From,Read(G,TEXT("Active")));
    Visible(G,Pin(Hide,TEXT("LoopBody")),At(G,TEXT("Pool"),Pin(Hide,TEXT("Index"))),false);
    auto* Reduced = Store(G,Pin(Hide,TEXT("Completed")),TEXT("Active"),From);
    auto* WasOpen = Branch(G,Reduced,Math(G,TEXT("Greater_FloatFloat"),Read(G,TEXT("NextScan")),nullptr,TEXT("0")));
    auto* Discard = ArrayCall(G,TEXT("Array_Clear"),TEXT("Candidates"),Then(WasOpen));
    auto* Drop = ArrayCall(G,TEXT("Array_Clear"),TEXT("Pending"),Then(Discard));
    auto* Idle = Store(G,Then(Drop),TEXT("Offset"),Constant(G,TEXT("0")));
    auto* Reset = ArrayCall(G,TEXT("Array_Clear"),TEXT("Targets"),Idle);
    auto* Zero = Constant(G,TEXT("0"));
    auto* Start = Store(G,Then(Reset),TEXT("Cursor"),Zero);
    Store(G,Start,TEXT("NextScan"),Out(Call(G,UKismetSystemLibrary::StaticClass(),TEXT("MakeLiteralFloat"))));
}

// Smooth the frame time before selecting a batch. Under load keep the old
// 192-slot minimum so even the last item is visited within four passes at 768.
FPin PositionBudget(UEdGraph* G, FPin& Exec)
{
    if (!AdaptiveMode) return Constant(G,TEXT("192"));
    auto* Delta = Out(Call(G,UGameplayStatics::StaticClass(),TEXT("GetWorldDeltaSeconds")));
    auto* Average = Call(G,UKismetMathLibrary::StaticClass(),TEXT("Lerp"));
    Wire(Read(G,TEXT("FrameCost")),Average,TEXT("A"));
    Wire(Delta,Average,TEXT("B"));
    Pin(Average,TEXT("Alpha"))->DefaultValue = TEXT("0.08");
    Exec = Store(G,Exec,TEXT("FrameCost"),Out(Average));
    auto* Cost = Read(G,TEXT("FrameCost"));
    auto* Medium = Call(G,UKismetMathLibrary::StaticClass(),TEXT("SelectInt"));
    Pin(Medium,TEXT("A"))->DefaultValue = TEXT("288");
    Pin(Medium,TEXT("B"))->DefaultValue = TEXT("384");
    Wire(Math(G,TEXT("Greater_FloatFloat"),Cost,nullptr,TEXT("0.0167")),Medium,TEXT("bPickA"));
    auto* Budget = Call(G,UKismetMathLibrary::StaticClass(),TEXT("SelectInt"));
    Pin(Budget,TEXT("A"))->DefaultValue = TEXT("192");
    Wire(Out(Medium),Budget,TEXT("B"));
    auto* Slow = Math(G,TEXT("Greater_FloatFloat"),Cost,nullptr,TEXT("0.025"));
    Wire(Slow,Budget,TEXT("bPickA"));
    return Out(Budget);
}

// Snap the offset to zero but keep the scanner's own rotation and scale.
// Rechecking the parent also handles reopened maps and replaced pawn roots.
void Follow(UEdGraph* G, FPin Exec, FPin Blip, FPin Target)
{
    if (!AdaptiveMode)
    {
        auto* Parent = Out(Call(G,USceneComponent::StaticClass(),TEXT("GetAttachParent"),nullptr,Blip));
        auto* TargetRoot = Out(Call(G,AActor::StaticClass(),TEXT("K2_GetRootComponent"),nullptr,Target));
        auto* Same = Branch(G,Exec,Math(G,TEXT("EqualEqual_ObjectObject"),Parent,TargetRoot));
        auto* Attach = Call(G,USceneComponent::StaticClass(),TEXT("K2_AttachToComponent"),Else(Same),Blip);
        Wire(TargetRoot,Attach,TEXT("Parent"));
        Pin(Attach,TEXT("LocationRule"))->DefaultValue = TEXT("SnapToTarget");
        Pin(Attach,TEXT("RotationRule"))->DefaultValue = TEXT("KeepWorld");
        Pin(Attach,TEXT("ScaleRule"))->DefaultValue = TEXT("KeepWorld");
        Pin(Attach,TEXT("bWeldSimulatedBodies"))->DefaultValue = TEXT("false");
        auto* Attached = Branch(G,Then(Attach),Out(Attach));
        // A rejected attachment still gets a sampled position.
        auto* Unlink = Call(G,USceneComponent::StaticClass(),TEXT("K2_DetachFromComponent"),Else(Attached),Blip);
        Pin(Unlink,TEXT("bCallModify"))->DefaultValue = TEXT("false");
        Exec = Then(Unlink);
    }
    auto* Place = Call(G,USceneComponent::StaticClass(),TEXT("K2_SetWorldLocation"),Exec,Blip);
    Wire(Out(Call(G,AActor::StaticClass(),TEXT("K2_GetActorLocation"),nullptr,Target)),Place,TEXT("NewLocation"));
}

void Refresh(UEdGraph* G, const FPalette& Palette)
{
    // A looping timer can fire several times in one long game frame.
    auto* Clock = Out(Call(G,UGameplayStatics::StaticClass(),TEXT("GetTimeSeconds")));
    auto* Fresh = Branch(G,EventPin(G,TEXT("Refresh")),Math(G,TEXT("Greater_FloatFloat"),Clock,Read(G,TEXT("LastRefresh"))));
    auto* Open = MapOpen(G,Store(G,Then(Fresh),TEXT("LastRefresh"),Clock));
    Standby(G,Else(Open),Palette.Normal);
    auto* Seq = Sequence(G,Then(Open));
    auto* Input = Sequence(G,Seq->GetThenPinGivenIndex(0));
    auto* PC = Out(Call(G,UGameplayStatics::StaticClass(),TEXT("GetPlayerController")));
    auto* Key = Call(G,APlayerController::StaticClass(),TEXT("IsInputKeyDown"),nullptr,PC);
    Pin(Key,TEXT("Key"))->DefaultValue = TEXT("L");
    auto* Toggle = Branch(G,Input->GetThenPinGivenIndex(0),Math(G,TEXT("BooleanAND"),Out(Key),
        Math(G,TEXT("Not_PreBool"),Read(G,TEXT("LootHeld")))));
    Store(G,Then(Toggle),TEXT("ShowLoot"),Math(G,TEXT("Not_PreBool"),Read(G,TEXT("ShowLoot"))));
    auto* Held = Store(G,Input->GetThenPinGivenIndex(1),TEXT("LootHeld"),Out(Key));
    Collect(G,Held,Clock,Palette);

    auto* Count = Length(G,TEXT("Targets"));
    auto* Ready = GrowPool(G,Seq->GetThenPinGivenIndex(1),Count,TEXT("48"),Palette.Normal);
    auto* End = Math(G,TEXT("Min"),Count,Length(G,TEXT("Pool")));
    auto* Trim = Range(G,Ready,End,Read(G,TEXT("Active")));
    Visible(G,Pin(Trim,TEXT("LoopBody")),At(G,TEXT("Pool"),Pin(Trim,TEXT("Index"))),false);
    auto* Saved = Store(G,Pin(Trim,TEXT("Completed")),TEXT("Active"),End);

    auto* Budget = PositionBudget(G,Saved);
    auto* Cursor = Read(G,TEXT("Cursor"));
    auto* Stop = Math(G,TEXT("Min"),End,Math(G,TEXT("Add_IntInt"),Cursor,Budget));
    auto* Loop = Range(G,Saved,Cursor,Stop);
    auto* Index = Pin(Loop,TEXT("Index"));
    auto* Blip = At(G,TEXT("Pool"),Index);
    auto* Target = At(G,TEXT("Targets"),Index);
    auto* Live = Branch(G,Pin(Loop,TEXT("LoopBody")),Valid(G,Target));
    auto* Move = Sequence(G,Then(Live));
    Follow(G,Move->GetThenPinGivenIndex(0),Blip,Target);
    auto* Draw = Sequence(G,Move->GetThenPinGivenIndex(1));
    Style(G,Draw->GetThenPinGivenIndex(0),Blip,Index,Target,Palette);
    Visible(G,Draw->GetThenPinGivenIndex(1),Blip,true);
    Visible(G,Else(Live),Blip,false);
    auto* Done = Branch(G,Pin(Loop,TEXT("Completed")),Math(G,TEXT("GreaterEqual_IntInt"),Stop,End));
    Store(G,Then(Done),TEXT("Cursor"),Constant(G,TEXT("0")));
    Store(G,Else(Done),TEXT("Cursor"),Stop);
}
