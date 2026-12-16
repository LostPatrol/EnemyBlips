// Author the blip geometry, material, and Blueprint used by the runtime.
#include "BlipAuthor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraphSchema_K2.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "StockScanner.h"
#include "Kismet/KismetStringLibrary.h"
#include "K2Node_Event.h"
#include "K2Node_CustomEvent.h"
#include "K2Node_CallArrayFunction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_DynamicCast.h"
#include "K2Node_EnumEquality.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_Self.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_MacroInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetArrayLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"

#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCustom.h"

#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "StaticMeshAttributes.h"

IMPLEMENT_PRIMARY_GAME_MODULE(FDefaultGameModuleImpl, FSD, "FSD");

namespace
{
// This namespace is shared by the authoring and runtime asset lookup.
constexpr TCHAR Root[] = TEXT("/Game/EnemyBlips/");
// Create or reopen an owned package by its short asset name.
UPackage* MakePackage(const TCHAR* Name)
{
    return CreatePackage(*(FString(Root) + Name));
}

// Save one asset with its runtime package identity.
bool Save(UObject* Asset)
{
    FAssetRegistryModule::AssetCreated(Asset);
    UPackage* Package = Asset->GetOutermost();
    const FString Path = FPackageName::LongPackageNameToFilename(Package->GetName(), TEXT(".uasset"));
    return UPackage::SavePackage(Package, Asset, RF_Public | RF_Standalone, *Path, GError);
}

// Match the scanner's BaseColor capture.
UMaterial* MakeMaterial(const TCHAR* Name, FLinearColor Tint, bool Shaded = false)
{
    auto* Material = NewObject<UMaterial>(MakePackage(Name), Name, RF_Public | RF_Standalone);
    Material->TwoSided = true;
    auto* Color = NewObject<UMaterialExpressionConstant3Vector>(Material);
    Material->Expressions.Add(Color);
    Material->SetShadingModel(MSM_DefaultLit);
    Color->Constant = Tint;
    Material->BaseColor.Expression = Color;
    if (Shaded) {
        // Scanner capture ignores lighting. Shade the sphere in BaseColor using
        // its radial normal so the rim follows the camera even as a boss pulses.
        auto* Shade = NewObject<UMaterialExpressionCustom>(Material);
        Material->Expressions.Add(Shade);
        Shade->OutputType = CMOT_Float3;
        Shade->Inputs.Reset();
        auto Input = [&](const TCHAR* Label, UMaterialExpression* Expression) {
            Material->Expressions.AddUnique(Expression);
            FCustomInput& Pin = Shade->Inputs.AddDefaulted_GetRef();
            Pin.InputName = Label;
            Pin.Input.Connect(0, Expression);
        };
        Input(TEXT("TintRGB"), Color);
        Input(TEXT("SurfaceWS"), NewObject<UMaterialExpressionWorldPosition>(Material));
        Input(TEXT("CenterWS"), NewObject<UMaterialExpression>(Material, FindObjectChecked<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionObjectPositionWS"))));
        Input(TEXT("ToEye"), NewObject<UMaterialExpressionCameraVectorWS>(Material));
        Shade->Code = TEXT(
            "float3 n = normalize(SurfaceWS - CenterWS);\n"
            "float rim = 1.0 - saturate(dot(n, ToEye));\n"
            "float top = saturate(n.z * 0.5 + 0.5);\n"
            "float3 body = TintRGB * (0.22 + 0.54 * top * top + 1.1 * rim);\n"
            "return saturate(body + (0.32 * rim * rim + 0.16 * top * top * top));");
        Material->BaseColor.Expression = Shade;
    }
    Material->PostEditChange();
    return Material;
}

UStaticMesh* MakeMesh(const TCHAR* Name, UMaterial* Material, float Radius)
{
    auto* Asset = NewObject<UStaticMesh>(MakePackage(Name), Name, RF_Public | RF_Standalone);
    FMeshDescription Mesh;
    FStaticMeshAttributes Attr(Mesh);
    Attr.Register();
    const FPolygonGroupID Group = Mesh.CreatePolygonGroup();
    const FName Slot(TEXT("Blip"));
    Attr.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
    Asset->GetStaticMaterials().Add(FStaticMaterial(Material, Slot, Slot));
    // Keep small and regular contacts at 32 triangles. Larger ones use 96.
    const bool Large = Radius > 42.f;
    const int Rings = Large ? 4 : 2;
    const int Sides = Large ? 12 : 8;
    auto Positions = Attr.GetVertexPositions();
    TArray<FVertexID> V;
    auto Vertex = [&](FVector P) {
        auto Id = Mesh.CreateVertex();
        Positions[Id] = P * Radius;
        V.Add(Id);
    };
    Vertex(FVector::UpVector);
    Vertex(-FVector::UpVector);
    for (int Ring = 0; Ring < Rings; ++Ring) {
        float Latitude = PI * (Ring + 1) / (Rings + 1);
        float R = Large ? FMath::Sin(Latitude) : .8944f;
        float Z = Large ? FMath::Cos(Latitude) : (Ring ? -.4472f : .4472f);
        for (int I = 0; I < Sides; ++I) {
            float Angle = (I + (Ring % 2) * .5f) * 2.f * PI / Sides;
            Vertex(FVector(R * FMath::Cos(Angle), R * FMath::Sin(Angle), Z));
        }
    }
    auto Face = [&](int A, int B, int C) {
        const FVertexInstanceID P[] = {Mesh.CreateVertexInstance(V[A]), Mesh.CreateVertexInstance(V[B]), Mesh.CreateVertexInstance(V[C])};
        Mesh.CreatePolygon(Group, MakeArrayView(P));
    };
    for (int I = 0; I < Sides; ++I) {
        int A = 2 + I, B = 2 + (I + 1) % Sides;
        Face(0, A, B);
        for (int Ring = 1; Ring < Rings; ++Ring) {
            if (Ring % 2) {
                Face(A, A + Sides, B);
                Face(B, A + Sides, B + Sides);
            } else {
                Face(A, A + Sides, B + Sides);
                Face(A, B + Sides, B);
            }
            A += Sides;
            B += Sides;
        }
        Face(1, B, A);
    }
    UStaticMesh::FBuildMeshDescriptionsParams Params;
    Params.bBuildSimpleCollision = false;
    const TArray<const FMeshDescription*> LodMeshes{&Mesh};
    return Asset->BuildFromMeshDescriptions(LodMeshes, Params) ? Asset : nullptr;
}

#include "Graph.inl"

// Register manually so the component stays independent of the actor root.
UK2Node_CallFunction* Component(UEdGraph* G, FPin Exec, UClass* Class, bool Deferred)
{
    auto* Add = Call(G, AActor::StaticClass(), TEXT("AddComponentByClass"), Exec);
    ClassPin(Add, TEXT("Class"), Class);
    Pin(Add, TEXT("bManualAttachment"))->DefaultValue = TEXT("true");
    Pin(Add, TEXT("bDeferredFinish"))->DefaultValue = Deferred ? TEXT("true") : TEXT("false");
    Wire(Out(Call(G, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"))), Add, TEXT("RelativeTransform"));
    return Add;
}

void AddBlip(UEdGraph* G, FPin Exec, UStaticMesh* Mesh)
{
    auto* Scanner = UTerrainScannerStaticMesh::StaticClass();
    auto* Add = Component(G, Exec, Scanner, true);
    auto* Item = Cast(G, Out(Add), Scanner);
    auto* Made = Branch(G, Then(Add), Valid(G, Item));
    auto* Started = Node<UK2Node_VariableSet>(G);
    Started->VariableReference.SetExternalMember(TEXT("bVisibleAtBeginPlay"), Scanner);
    Started->AllocateDefaultPins();
    Wire(Then(Made), Started, TEXT("execute"));
    Wire(Item, Started, TEXT("self"));
    Pin(Started, TEXT("bVisibleAtBeginPlay"))->DefaultValue = TEXT("false");
    auto* Set = Call(G, Scanner, TEXT("SetStaticMesh"), Then(Started), Item);
    Pin(Set, TEXT("NewMesh"))->DefaultObject = Mesh;
    auto* Collision = Call(G, Scanner, TEXT("SetCollisionEnabled"), Then(Set), Item);
    Pin(Collision, TEXT("NewType"))->DefaultValue = TEXT("NoCollision");
    auto* Shadow = Call(G, Scanner, TEXT("SetCastShadow"), Then(Collision), Item);
    Pin(Shadow, TEXT("NewCastShadow"))->DefaultValue = TEXT("false");
    auto* Capture = Call(G, Scanner, TEXT("SetVisibleInSceneCaptureOnly"), Then(Shadow), Item);
    Pin(Capture, TEXT("bValue"))->DefaultValue = TEXT("true");
    auto* Finish = Call(G, AActor::StaticClass(), TEXT("FinishAddComponent"), Then(Capture));
    Wire(Item, Finish, TEXT("Component"));
    Pin(Finish, TEXT("bManualAttachment"))->DefaultValue = TEXT("true");
    Wire(Out(Call(G, UKismetMathLibrary::StaticClass(), TEXT("MakeTransform"))), Finish, TEXT("RelativeTransform"));
    auto* Added = ArrayCall(G, TEXT("Array_Add"), TEXT("Pool"), Then(Finish), Item);
    ArrayCall(G, TEXT("Array_Add"), TEXT("Bound"), Then(Added));
}


struct FPalette
{
    UStaticMesh *Normal, *Small, *Large, *Boss, *Fixed, *Air, *TinyAir, *HeavyAir;
};

#include "Draw.inl"
}

int32 UBlipAuthorCommandlet::Main(const FString&)
{
    auto* Red = MakeMaterial(TEXT("M_Red"), FLinearColor(1.f,.005f,.005f));
    auto* Orange = MakeMaterial(TEXT("M_Orange"), FLinearColor(1.f,.28f,.003f));
    auto* Purple = MakeMaterial(TEXT("M_Purple"), FLinearColor(.46f,.025f,1.f),true);
    auto* LargeRed = MakeMaterial(TEXT("M_LargeRed"), FLinearColor(1.f,.005f,.005f),true);
    auto* LargeOrange = MakeMaterial(TEXT("M_LargeOrange"), FLinearColor(1.f,.28f,.003f),true);
    if (!Save(LargeRed) || !Save(LargeOrange)) return 1;
    if (!Save(Red) || !Save(Orange) || !Save(Purple)) return 1;
    FPalette Palette {
        MakeMesh(TEXT("SM_Blip"),Red,42.f), MakeMesh(TEXT("SM_Small"),Red,26.f),
        MakeMesh(TEXT("SM_Large"),LargeRed,57.f), MakeMesh(TEXT("SM_Boss"),LargeRed,86.f),
        MakeMesh(TEXT("SM_Fixed"),Purple,68.f), MakeMesh(TEXT("SM_Air"),Orange,42.f),
        MakeMesh(TEXT("SM_TinyAir"),Orange,26.f), MakeMesh(TEXT("SM_HeavyAir"),LargeOrange,68.f)
    };
    for (auto* Mesh : {Palette.Normal,Palette.Small,Palette.Large,Palette.Boss,
                       Palette.Fixed,Palette.Air,Palette.TinyAir,Palette.HeavyAir})
        if (!Mesh || !Save(Mesh)) return 1;

    auto* BP = Blueprint(TEXT("InitCave"));
    using K = UEdGraphSchema_K2;
    Field(BP, TEXT("Pool"), K::PC_Object, UTerrainScannerStaticMesh::StaticClass(), true);
    Field(BP, TEXT("Targets"), K::PC_Object, AFSDPawn::StaticClass(), true);
    Field(BP, TEXT("Kinds"), K::PC_Class, AActor::StaticClass(), true);
    Field(BP, TEXT("Symbols"), K::PC_Object, UStaticMesh::StaticClass(), true);
    Field(BP, TEXT("Candidates"), K::PC_Object, AActor::StaticClass(), true);
    Field(BP, TEXT("Pending"), K::PC_Object, AFSDPawn::StaticClass(), true);
    Field(BP, TEXT("Bound"), K::PC_Object, AFSDPawn::StaticClass(), true);
    Field(BP, TEXT("Offset"), K::PC_Int);
    Field(BP, TEXT("LastRefresh"), K::PC_Float);
    Field(BP, TEXT("Drawing"), K::PC_Object, UStaticMesh::StaticClass());
    Field(BP, TEXT("EnemyPath"), K::PC_String);
    Field(BP, TEXT("Scanner"), K::PC_Object, ATerrainScannerItem::StaticClass());
    Field(BP, TEXT("NextScan"), K::PC_Float);
    Field(BP, TEXT("Active"), K::PC_Int);
    Field(BP, TEXT("Reserve"), K::PC_Int);
    Field(BP, TEXT("Cursor"), K::PC_Int);
    Field(BP, TEXT("NextWarm"), K::PC_Float);
    Field(BP, TEXT("Limit"), K::PC_Int);
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
    auto* G = BP->UbergraphPages[0];
    Timer(G, BeginPlay(G), TEXT("Refresh"), TEXT("0.02"));
    Refresh(G, Palette);
    FKismetEditorUtilities::CompileBlueprint(BP);
    return BP->Status != BS_Error && Save(BP) ? 0 : 1;
}
