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

void Collect(UEdGraph* G, FPin Exec, const FPalette& P)
{
    auto* Clear = ArrayCall(G, TEXT("Array_Clear"), TEXT("Targets"), Exec);
    auto* ClearIcons = ArrayCall(G,TEXT("Array_Clear"),TEXT("IconIds"),Then(Clear));
    auto* Find = Call(G, UGameplayStatics::StaticClass(), TEXT("GetAllActorsOfClass"), Then(ClearIcons));
    ClassPin(Find, TEXT("ActorClass"), AFSDPawn::StaticClass());
    auto* Loop = Each(G, Then(Find), Pin(Find, TEXT("OutActors")));
    auto* Pawn = Cast(G, Pin(Loop, TEXT("Array Element")), AFSDPawn::StaticClass());
    auto* Attitude = Out(Call(G, AFSDPawn::StaticClass(), TEXT("GetAttitude"), nullptr, Pawn));
    auto* Hostile = Branch(G, Pin(Loop,TEXT("LoopBody")), Math(G,TEXT("EqualEqual_ByteByte"),Attitude,nullptr,TEXT("2")));
    auto* Health = Out(Call(G, AFSDPawn::StaticClass(), TEXT("GetHealthComponent"), nullptr, Pawn));
    auto* HasHealth = Branch(G, Then(Hostile), Valid(G,Health));
    auto* Alive = Branch(G, Then(HasHealth), Out(Call(G,UHealthComponentBase::StaticClass(),TEXT("IsAlive"),nullptr,Health)));
    auto* Added = ArrayCall(G,TEXT("Array_Add"),TEXT("Targets"),Then(Alive),Pawn);
    auto* Class = Call(G,UGameplayStatics::StaticClass(),TEXT("GetObjectClass"));
    Wire(Pawn,Class,TEXT("Object"));
    auto* Kind = ArrayCall(G,TEXT("Array_AddUnique"),TEXT("Kinds"),Then(Added),Out(Class));
    auto* Seq = Sequence(G,Then(Kind));
    auto* New = Branch(G,Seq->GetThenPinGivenIndex(0),Math(G,TEXT("GreaterEqual_IntInt"),Out(Kind),Length(G,TEXT("Symbols"))));
    CacheSymbol(G,Then(New),Out(Class),P);
    // Array_AddUnique returns INDEX_NONE for an existing class on this build.
    auto* Lookup = ArrayCall(G,TEXT("Array_Find"),TEXT("Kinds"),nullptr,Out(Class));
    ArrayCall(G,TEXT("Array_Add"),TEXT("IconIds"),Seq->GetThenPinGivenIndex(1),Out(Lookup));
}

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
    auto* WasOpen = Branch(G,Reduced,Math(G,TEXT("Greater_IntInt"),Length(G,TEXT("Targets")),nullptr,TEXT("0")));
    auto* Reset = ArrayCall(G,TEXT("Array_Clear"),TEXT("Targets"),Then(WasOpen));
    auto* Zero = Constant(G,TEXT("0"));
    auto* Start = Store(G,Then(Reset),TEXT("Cursor"),Zero);
    Store(G,Start,TEXT("NextScan"),Out(Call(G,UKismetSystemLibrary::StaticClass(),TEXT("MakeLiteralFloat"))));
}

void Refresh(UEdGraph* G, const FPalette& Palette)
{
    auto* Open = MapOpen(G, EventPin(G,TEXT("Refresh")));
    Standby(G,Else(Open),Palette.Normal);
    auto* Seq = Sequence(G,Then(Open));
    auto* Clock = Out(Call(G, UGameplayStatics::StaticClass(), TEXT("GetTimeSeconds")));
    auto* Due = Branch(G,Seq->GetThenPinGivenIndex(0),Math(G,TEXT("GreaterEqual_FloatFloat"),Clock,Read(G,TEXT("NextScan"))));
    Collect(G, Store(G,Then(Due),TEXT("NextScan"),Math(G,TEXT("Add_FloatFloat"),Clock,nullptr,TEXT("0.18"))),Palette);

    auto* Count = Length(G,TEXT("Targets"));
    auto* Ready = GrowPool(G,Seq->GetThenPinGivenIndex(1),Count,TEXT("48"),Palette.Normal);
    auto* End = Math(G,TEXT("Min"),Count,Length(G,TEXT("Pool")));
    auto* Trim = Range(G,Ready,End,Read(G,TEXT("Active")));
    Visible(G,Pin(Trim,TEXT("LoopBody")),At(G,TEXT("Pool"),Pin(Trim,TEXT("Index"))),false);
    auto* Saved = Store(G,Pin(Trim,TEXT("Completed")),TEXT("Active"),End);

    // Keep full 3D coordinates. Advance through 192 slots per timer firing.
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
    Style(G,Draw->GetThenPinGivenIndex(0),Blip,Index,Palette);
    Visible(G,Draw->GetThenPinGivenIndex(1),Blip,true);
    Visible(G,Else(Live),Blip,false);
    auto* Done = Branch(G,Pin(Loop,TEXT("Completed")),Math(G,TEXT("GreaterEqual_IntInt"),Stop,End));
    Store(G,Then(Done),TEXT("Cursor"),Constant(G,TEXT("0")));
    Store(G,Else(Done),TEXT("Cursor"),Stop);
}
