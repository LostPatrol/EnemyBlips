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

// Filter a snapshot in slices. Only publish complete lists to the position loop.
void Collect(UEdGraph* G, FPin Exec, FPin Clock)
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
    auto* Hostile = Branch(G,Then(Exists),Math(G,TEXT("EqualEqual_ByteByte"),Attitude,nullptr,TEXT("2")));
    auto* Health = Out(Call(G,AFSDPawn::StaticClass(),TEXT("GetHealthComponent"),nullptr,Pawn));
    auto* HasHealth = Branch(G,Then(Hostile),Valid(G,Health));
    auto* Alive = Branch(G,Then(HasHealth),Out(Call(G,UHealthComponentBase::StaticClass(),TEXT("IsAlive"),nullptr,Health)));
    ArrayCall(G,TEXT("Array_Add"),TEXT("Pending"),Then(Alive),Pawn);
    auto* Done = Branch(G,Pin(Loop,TEXT("Completed")),Math(G,TEXT("GreaterEqual_IntInt"),End,Count));
    Store(G,Else(Done),TEXT("Offset"),End);
    auto* Publish = Store(G,Then(Done),TEXT("Targets"),Read(G,TEXT("Pending")));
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

void Refresh(UEdGraph* G, const FPalette& Palette)
{
    // A looping timer can fire several times in one long game frame.
    auto* Clock = Out(Call(G,UGameplayStatics::StaticClass(),TEXT("GetTimeSeconds")));
    auto* Fresh = Branch(G,EventPin(G,TEXT("Refresh")),Math(G,TEXT("Greater_FloatFloat"),Clock,Read(G,TEXT("LastRefresh"))));
    auto* Open = MapOpen(G,Store(G,Then(Fresh),TEXT("LastRefresh"),Clock));
    Standby(G,Else(Open),Palette.Normal);
    // One local position update for every marker, independent of enemy count.
    auto* Local = Out(Call(G, UGameplayStatics::StaticClass(), TEXT("GetPlayerPawn")));
    auto* Location = Out(Call(G,AActor::StaticClass(),TEXT("K2_GetActorLocation"),nullptr,Local));
    auto* Value = Call(G,UKismetMathLibrary::StaticClass(),TEXT("Conv_VectorToLinearColor"));
    Wire(Location,Value,TEXT("InVec"));
    auto* Update = Call(G,UKismetMaterialLibrary::StaticClass(),TEXT("SetVectorParameterValue"),
        Then(Branch(G,Then(Open),Valid(G,Local))));
    Pin(Update,TEXT("Collection"))->DefaultObject = Observer;
    Pin(Update,TEXT("ParameterName"))->DefaultValue = TEXT("ObserverPosition");
    Wire(Out(Value),Update,TEXT("ParameterValue"));
    auto* Seq = Sequence(G,Then(Update));
    Collect(G,Seq->GetThenPinGivenIndex(0),Clock);

    auto* Count = Length(G,TEXT("Targets"));
    auto* Ready = GrowPool(G,Seq->GetThenPinGivenIndex(1),Count,TEXT("48"),Palette.Normal);
    auto* End = Math(G,TEXT("Min"),Count,Length(G,TEXT("Pool")));
    auto* Trim = Range(G,Ready,End,Read(G,TEXT("Active")));
    Visible(G,Pin(Trim,TEXT("LoopBody")),At(G,TEXT("Pool"),Pin(Trim,TEXT("Index"))),false);
    auto* Saved = Store(G,Pin(Trim,TEXT("Completed")),TEXT("Active"),End);

    // Keep full 3D coordinates. Advance through 192 slots per game frame.
    auto* Cursor = Read(G,TEXT("Cursor"));
    auto* Stop = Math(G,TEXT("Min"),End,Math(G,TEXT("Add_IntInt"),Cursor,nullptr,TEXT("192")));
    auto* Loop = Range(G,Saved,Cursor,Stop);
    auto* Index = Pin(Loop,TEXT("Index"));
    auto* Blip = At(G,TEXT("Pool"),Index);
    auto* Target = At(G,TEXT("Targets"),Index);
    auto* Live = Branch(G,Pin(Loop,TEXT("LoopBody")),Valid(G,Target));
    auto* Place = Call(G,USceneComponent::StaticClass(),TEXT("K2_SetWorldLocation"),Then(Live),Blip);
    Wire(Out(Call(G,AActor::StaticClass(),TEXT("K2_GetActorLocation"),nullptr,Target)),Place,TEXT("NewLocation"));
    auto* Draw = Sequence(G,Then(Place));
    Style(G,Draw->GetThenPinGivenIndex(0),Blip,Index,Target,Palette);
    Visible(G,Draw->GetThenPinGivenIndex(1),Blip,true);
    Visible(G,Else(Live),Blip,false);
    auto* Done = Branch(G,Pin(Loop,TEXT("Completed")),Math(G,TEXT("GreaterEqual_IntInt"),Stop,End));
    Store(G,Then(Done),TEXT("Cursor"),Constant(G,TEXT("0")));
    Store(G,Else(Done),TEXT("Cursor"),Stop);
}
