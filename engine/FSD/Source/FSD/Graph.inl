// Small graph-building helpers shared by the authored Blueprint paths.

// Allocate and lay out a node in the generated graph.
template<class T>
T* Node(UEdGraph* Graph)
{
    auto* Result = NewObject<T>(Graph);
    Graph->AddNode(Result, false, false);
    Result->CreateNewGuid();
    Result->NodePosX = (Graph->Nodes.Num() % 8) * 340;
    Result->NodePosY = (Graph->Nodes.Num() / 8) * 270;
    return Result;
}

// Resolve reflected pin names at authoring time.
UEdGraphPin* Pin(UEdGraphNode* GraphNode, const TCHAR* Name)
{
    auto* Result = GraphNode->FindPin(FName(Name));
    checkf(Result, TEXT("%s is missing pin %s"), *GraphNode->GetNodeTitle(ENodeTitleType::ListView).ToString(), Name);
    return Result;
}

// Let the Blueprint schema specialize generic pins and verify each connection.
void Wire(UEdGraphPin* From, UEdGraphNode* To, const TCHAR* Key)
{
    checkf(GetDefault<UEdGraphSchema_K2>()->TryCreateConnection(From, Pin(To, Key)),
        TEXT("Cannot connect %s to %s.%s"), *From->PinName.ToString(),
        *To->GetNodeTitle(ENodeTitleType::ListView).ToString(), Key);
}

// Read a Kismet function's ordinary return pin.
UEdGraphPin* Out(UEdGraphNode* CallNode) { return Pin(CallNode, TEXT("ReturnValue")); }

// Continue along a node's execution output.
UEdGraphPin* Then(UEdGraphNode* GraphNode) { return Pin(GraphNode, TEXT("then")); }

// Instantiate an existing reflected Blueprint function.
template<class T = UK2Node_CallFunction>
T* Call(UEdGraph* Graph, UClass* Class, const TCHAR* Name, UEdGraphPin* Exec = nullptr, UEdGraphPin* Target = nullptr)
{
    auto* Function = Class->FindFunctionByName(FName(Name));
    checkf(Function, TEXT("Missing function %s.%s"), *Class->GetName(), Name);
    auto* Result = Node<T>(Graph);
    Result->SetFromFunction(Function);
    Result->AllocateDefaultPins();
    if (Exec) { Wire(Exec, Result, TEXT("execute")); }
    if (Target) { Wire(Target, Result, TEXT("self")); }
    return Result;
}

// Read a graph variable or a field on an existing object.
UEdGraphPin* Read(UEdGraph* Graph, const TCHAR* Name, UClass* Class = nullptr, UEdGraphPin* Target = nullptr)
{
    auto* Result = Node<UK2Node_VariableGet>(Graph);
    if (Class) { Result->VariableReference.SetExternalMember(FName(Name), Class); }
    else { Result->VariableReference.SetSelfMember(FName(Name)); }
    Result->AllocateDefaultPins();
    if (Target) { Wire(Target, Result, TEXT("self")); }
    return Pin(Result, Name);
}

// Set an object class argument without adding a game-content dependency.
void ClassPin(UEdGraphNode* GraphNode, const TCHAR* Name, UClass* Class)
{
    GetDefault<UEdGraphSchema_K2>()->TrySetDefaultObject(*Pin(GraphNode, Name), Class);
}

// Cast through the game module's reflected class identity.
UEdGraphPin* Cast(UEdGraph* Graph, UEdGraphPin* Input, UClass* Class)
{
    auto* Result = Node<UK2Node_DynamicCast>(Graph);
    Result->TargetType = Class;
    Result->SetPurity(true);
    Result->AllocateDefaultPins();
    Wire(Input, Result, TEXT("Object"));
    return Result->GetCastResultPin();
}

// Validate an object reference before evaluating dependent nodes.
UEdGraphPin* Valid(UEdGraph* Graph, UEdGraphPin* Object)
{
    auto* Result = Call(Graph, UKismetSystemLibrary::StaticClass(), TEXT("IsValid"));
    Wire(Object, Result, TEXT("Object"));
    return Out(Result);
}

// Execute only the applicable side of a conditional path.
UK2Node_IfThenElse* Branch(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Condition)
{
    auto* Result = Node<UK2Node_IfThenElse>(Graph);
    Result->AllocateDefaultPins();
    Wire(Exec, Result, TEXT("execute"));
    Wire(Condition, Result, TEXT("Condition"));
    return Result;
}

// Build a stock ForEachLoop over an already collected array.
UK2Node_MacroInstance* Each(UEdGraph* Graph, UEdGraphPin* Exec, UEdGraphPin* Array)
{
    auto* Library = LoadObject<UBlueprint>(nullptr, TEXT("/Engine/EditorBlueprintResources/StandardMacros.StandardMacros"));
    check(Library);
    auto** Loop = Library->MacroGraphs.FindByPredicate([](UEdGraph* Item) { return Item->GetFName() == TEXT("ForEachLoop"); });
    check(Loop);
    auto* Result = Node<UK2Node_MacroInstance>(Graph);
    Result->SetMacroGraph(*Loop);
    Result->AllocateDefaultPins();
    Wire(Exec, Result, TEXT("Exec"));
    Wire(Array, Result, TEXT("Array"));
    return Result;
}

// Operate on a typed Blueprint array, allowing Unreal to resolve generic pins.
UK2Node_CallArrayFunction* ArrayCall(UEdGraph* Graph, const TCHAR* Name, const TCHAR* Container,
    UEdGraphPin* Exec = nullptr, UEdGraphPin* Item = nullptr)
{
    auto* Result = Call<UK2Node_CallArrayFunction>(Graph, UKismetArrayLibrary::StaticClass(), Name, Exec);
    Wire(Read(Graph, Container), Result, TEXT("TargetArray"));
    if (Item) { Wire(Item, Result, Result->FindPin(TEXT("NewItem")) ? TEXT("NewItem") : TEXT("ItemToFind")); }
    return Result;
}

using FPin = UEdGraphPin*;

FPin Else(UEdGraphNode* N) { return Pin(N, TEXT("else")); }

UBlueprint* Blueprint(const TCHAR* Name)
{
    return FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), MakePackage(Name), Name,
        BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
}

void Field(UBlueprint* BP, const TCHAR* Name, FName Type, UObject* Sub = nullptr, bool Array = false, bool Net = false)
{
    FEdGraphPinType T;
    T.PinCategory = Type;
    T.PinSubCategoryObject = Sub;
    if (Array) T.ContainerType = EPinContainerType::Array;
    check(FBlueprintEditorUtils::AddMemberVariable(BP, Name, T));
    if (Net) BP->NewVariables.Last().PropertyFlags |= CPF_Net;
}

FPin Store(UEdGraph* G, FPin Exec, const TCHAR* Key, FPin Value)
{
    auto* Set = Node<UK2Node_VariableSet>(G);
    Set->VariableReference.SetSelfMember(Key);
    Set->AllocateDefaultPins();
    Wire(Exec, Set, TEXT("execute"));
    Wire(Value, Set, Key);
    return Then(Set);
}

FPin BeginPlay(UEdGraph* G)
{
    auto* Event = Node<UK2Node_Event>(G);
    Event->EventReference.SetExternalMember(TEXT("ReceiveBeginPlay"), AActor::StaticClass());
    Event->bOverrideFunction = true;
    Event->AllocateDefaultPins();
    return Then(Event);
}

FPin EventPin(UEdGraph* G, const TCHAR* Name)
{
    auto* Event = Node<UK2Node_CustomEvent>(G);
    Event->CustomFunctionName = Name;
    Event->AllocateDefaultPins();
    return Then(Event);
}

FPin Timer(UEdGraph* G, FPin Exec, const TCHAR* Name, const TCHAR* Rate)
{
    auto* Self = Node<UK2Node_Self>(G);
    Self->AllocateDefaultPins();
    auto* Task = Call(G, UKismetSystemLibrary::StaticClass(), TEXT("K2_SetTimer"), Exec);
    Wire(Pin(Self, TEXT("self")), Task, TEXT("Object"));
    Pin(Task, TEXT("FunctionName"))->DefaultValue = Name;
    Pin(Task, TEXT("Time"))->DefaultValue = Rate;
    Pin(Task, TEXT("bLooping"))->DefaultValue = TEXT("true");
    return Then(Task);
}

FPin Math(UEdGraph* G, const TCHAR* Name, FPin A, FPin B = nullptr, const TCHAR* Constant = nullptr)
{
    auto* Op = Call(G, UKismetMathLibrary::StaticClass(), Name);
    Wire(A, Op, TEXT("A"));
    if (B) Wire(B, Op, TEXT("B"));
    if (Constant) Pin(Op, TEXT("B"))->DefaultValue = Constant;
    return Out(Op);
}
