// Author the blip geometry, material, and Blueprint used by the runtime.
#include "BlipAuthor.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "EdGraphSchema_K2.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "GameFramework/PlayerController.h"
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
#include "Kismet/BlueprintSetLibrary.h"
#include "Kismet/KismetMathLibrary.h"
#include "Kismet/KismetSystemLibrary.h"

#include "K2Node_VariableGet.h"
#include "K2Node_VariableSet.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionCustom.h"

#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionScreenPosition.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionScalarParameter.h"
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

enum class EContact { Tiny, Regular, Large, Boss, Facet };

// Match the scanner's BaseColor capture.
UMaterial* MakeMaterial(const TCHAR* Name, FLinearColor Tint, EContact Style = EContact::Large, bool AllowElite = true)
{
    auto* Material = NewObject<UMaterial>(MakePackage(Name), Name, RF_Public | RF_Standalone);
    Material->TwoSided = true;
    auto* Color = NewObject<UMaterialExpressionConstant3Vector>(Material);
    Material->Expressions.Add(Color);
    Material->SetShadingModel(MSM_DefaultLit);
    Color->Constant = Tint;
    Material->BaseColor.Expression = Color;
    Material->BlendMode = BLEND_Masked;
    {
        // Scanner capture ignores lighting. Shade the sphere in BaseColor using
        // its radial normal so the rim follows the camera even as a boss pulses.
        auto* Shade = NewObject<UMaterialExpressionCustom>(Material);
        Material->Expressions.Add(Shade);
        Shade->OutputType = CMOT_Float4;
        Shade->Inputs.Reset();
        auto Input = [&](const TCHAR* Label, UMaterialExpression* Expression) {
            Material->Expressions.AddUnique(Expression);
            FCustomInput& Pin = Shade->Inputs.AddDefaulted_GetRef();
            Pin.InputName = Label;
            Pin.Input.Connect(0, Expression);
        };
        Input(TEXT("TintRGB"), Color);
        auto* Surface = NewObject<UMaterialExpressionWorldPosition>(Material);
        auto* Center = NewObject<UMaterialExpression>(Material, FindObjectChecked<UClass>(nullptr, TEXT("/Script/Engine.MaterialExpressionObjectPositionWS")));
        auto* Elite = NewObject<UMaterialExpressionScalarParameter>(Material);
        Elite->ParameterName = TEXT("Elite");
        Elite->bUseCustomPrimitiveData = AllowElite;
        Elite->DefaultValue = 0.f;
        Elite->PrimitiveDataIndex = 0;
        Input(TEXT("EliteFlag"),Elite);
        Input(TEXT("SurfaceWS"),Surface);
        Input(TEXT("CenterWS"),Center);
        // Pulse in the vertex shader, preserving the existing Boss scale and ring.
        if (AllowElite && Style != EContact::Boss) {
            auto* Breath = NewObject<UMaterialExpressionCustom>(Material);
            auto* Time = NewObject<UMaterialExpressionTime>(Material);
            Material->Expressions.Add(Breath);
            Material->Expressions.Add(Time);
            Breath->OutputType = CMOT_Float3;
            Breath->Inputs.Reset();
            auto Bind = [&](const TCHAR* Label, UMaterialExpression* Expression) {
                auto& Param = Breath->Inputs.AddDefaulted_GetRef();
                Param.InputName = Label;
                Param.Input.Connect(0,Expression);
            };
            Bind(TEXT("SurfaceWS"),Surface);
            Bind(TEXT("CenterWS"),Center);
            Bind(TEXT("EliteFlag"),Elite);
            Bind(TEXT("Seconds"),Time);
            Breath->Code = TEXT("return (SurfaceWS-CenterWS)*EliteFlag*(0.10+0.09*sin(Seconds*4.18879));");
            Material->WorldPositionOffset.Expression = Breath;
        }
        Input(TEXT("ToEye"), NewObject<UMaterialExpressionCameraVectorWS>(Material));
        Input(TEXT("MapUV"),NewObject<UMaterialExpression>(Material,
            FindObjectChecked<UClass>(nullptr,TEXT("/Script/Engine.MaterialExpressionScreenPosition"))));

        // Both scanners center the local arrow in their square capture.
        Shade->Code = TEXT(R"(
            float2 offset = MapUV.xy - float2(0.5,0.5);
            float mask = step(0.001444, dot(offset,offset));
            float3 delta = SurfaceWS - CenterWS;
        )");
        if (Style == EContact::Boss) {
            Input(TEXT("Seconds"), NewObject<UMaterialExpressionTime>(Material));
            // A second shell in the same draw supplies the camera-facing ring.
            // Fade its red intensity because the capture reads opaque BaseColor.
            Shade->Code += TEXT(R"(
                if (dot(delta,delta) > 19600) {
                    float t = frac(Seconds / 1.8);
                    float d = length(cross(delta,ToEye));
                    float ringDistance = abs(d - lerp(110,228,t));
                    float fade = 1 - smoothstep(0.34,1,t);
                    return float4(float3(1,0.007,0.002) * fade,
                        mask * step(ringDistance, 8.5) * step(0.025,fade));
                }
            )");
        }
        // Preserve the original hue in the center and whiten the outer rim.
        Shade->Code += TEXT(R"(
            float facing = abs(dot(normalize(delta),ToEye));
            float white = EliteFlag * (1 - smoothstep(0.44,0.72,facing));
        )");
        if (Style == EContact::Facet) {
            // Screen derivatives give a constant normal per face without shared vertex normals.
            Shade->Code += TEXT(R"(
                float3 n = normalize(cross(ddx(delta),ddy(delta)));
                n *= dot(n,ToEye) < 0 ? -1 : 1;
                float lit = saturate(0.5 + dot(n,float3(-0.24,-0.30,0.32)));
                float edge = 1 - saturate(dot(n,ToEye));
                float3 facet = saturate(TintRGB*(0.42+0.75*lit)+0.12*edge*edge);
                return float4(lerp(facet,float3(1,1,1),white),mask);
            )");
        } else if (Style == EContact::Tiny) {
            Shade->Code += TEXT("return float4(lerp(TintRGB,float3(1,1,1),white),mask);");
        } else {
            Shade->Code += TEXT(R"(
                float3 n = normalize(delta);
                float rim = 1 - saturate(dot(n,ToEye));
                float top = saturate(0.5 + n.z * 0.5);
                float3 rgb = TintRGB * (0.29 + 0.54 * top * top + 1.05 * rim);
                rgb += (0.14 * rim * rim + 0.075 * top * top * top);
            )");
            if (Style == EContact::Regular)
                Shade->Code += TEXT("rgb = lerp(TintRGB,rgb,0.38);");
            Shade->Code += TEXT("return float4(lerp(saturate(rgb),float3(1,1,1),white),mask);");
        }
        auto* Alpha = NewObject<UMaterialExpressionComponentMask>(Material);
        Alpha->Input.Connect(0,Shade);
        Alpha->R = Alpha->G = Alpha->B = false;
        Alpha->A = true;
        Material->Expressions.Add(Alpha);
        Material->OpacityMask.Expression = Alpha;
        Material->BaseColor.Expression = Shade;
    }
    Material->PostEditChange();
    return Material;
}

enum class EShape { Sphere, Pyramid, Inverted, Diamond };
UStaticMesh* MakeMesh(const TCHAR* Name, UMaterial* Material, float Radius, EShape Shape = EShape::Sphere, bool RingShell = false)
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
    auto Geometry = [&](float Size) {
        V.Reset();
        auto Vertex = [&](FVector P) {
            auto Id = Mesh.CreateVertex();
            Positions[Id] = P * Size;
            V.Add(Id);
        };
        auto Triangle = [&](int A, int B, int C) {
            const FVertexInstanceID Points[] = {Mesh.CreateVertexInstance(V[A]), Mesh.CreateVertexInstance(V[B]), Mesh.CreateVertexInstance(V[C])};
            Mesh.CreatePolygon(Group, MakeArrayView(Points));
        };
        if (Shape != EShape::Sphere) {
            const bool Diamond = Shape == EShape::Diamond;
            const float Sign = Shape == EShape::Inverted ? -1.f : 1.f;
            const int N = Diamond ? 4 : 3;
            Vertex(FVector(0,0,Sign * 1.45f));
            for (int i = 0; i < N; ++i) {
                const float Angle = i * 2.f * PI / N;
                Vertex(FVector(1.23f * FMath::Cos(Angle), 1.23f * FMath::Sin(Angle), Diamond ? 0.f : -Sign * .85f));
            }
            if (Diamond) Vertex(FVector(0,0,-1.45f));
            for (int i = 0; i < N; ++i) {
                const int A = i + 1, B = (i + 1) % N + 1;
                if (Sign > 0) Triangle(0,A,B); else Triangle(0,B,A);
                if (Diamond) Triangle(5,B,A);
            }
            if (!Diamond) {
                if (Sign > 0) Triangle(1,3,2); else Triangle(1,2,3);
            }
            return;
        }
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
        auto& Face = Triangle;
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
    };
    Geometry(Radius);
    if (RingShell) Geometry(340.f);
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
    // Let the local scanner apply its explored volume to pooled contacts.
    auto* Fog = Node<UK2Node_VariableSet>(G);
    Fog->VariableReference.SetExternalMember(TEXT("bUseFogOfWar"), Scanner);
    Fog->AllocateDefaultPins();
    Wire(Then(Started), Fog, TEXT("execute"));
    Wire(Item, Fog, TEXT("self"));
    Pin(Fog, TEXT("bUseFogOfWar"))->DefaultValue = TEXT("true");
    auto* Set = Call(G, Scanner, TEXT("SetStaticMesh"), Then(Fog), Item);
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
    // Follow translation only. Surface orientation and pulse size belong to the scanner.
    auto* Absolute = Call(G,USceneComponent::StaticClass(),TEXT("SetAbsolute"),Then(Finish),Item);
    Pin(Absolute,TEXT("bNewAbsoluteRotation"))->DefaultValue = TEXT("true");
    Pin(Absolute,TEXT("bNewAbsoluteScale"))->DefaultValue = TEXT("true");
    auto* Added = ArrayCall(G, TEXT("Array_Add"), TEXT("Pool"), Then(Absolute), Item);
    auto* Bound = ArrayCall(G, TEXT("Array_Add"), TEXT("Bound"), Then(Added));
    ArrayCall(G,TEXT("Array_Add"),TEXT("EliteFlags"),Then(Bound));
}


struct FPalette
{
    UStaticMesh *Normal, *Small, *Large, *Boss, *Fixed, *Air, *TinyAir, *HeavyAir, *Infector, *Ceiling, *Loot, *Gold, *Hoarder, *Prospector, *Hive, *Swarm;
};

// Author only the selected movement graph. Never switch modes in a player package.
bool AdaptiveMode = false;
#include "Draw.inl"
}

int32 UBlipAuthorCommandlet::Main(const FString& Params)
{
    AdaptiveMode = FParse::Param(*Params,TEXT("Adaptive"));
    FLinearColor Crimson(1.f,.002f,.002f), Amber(1.f,.28f,.003f);
    auto* Red = MakeMaterial(TEXT("M_Red"),Crimson,EContact::Regular);
    auto* Orange = MakeMaterial(TEXT("M_Orange"),Amber,EContact::Facet);
    auto* TinyRed = MakeMaterial(TEXT("M_TinyRed"),Crimson,EContact::Tiny);
    auto* TinyOrange = MakeMaterial(TEXT("M_TinyOrange"),Amber,EContact::Facet);
    auto* Purple = MakeMaterial(TEXT("M_Purple"),FLinearColor(.46f,.025f,1.f),EContact::Facet);
    auto* LargeRed = MakeMaterial(TEXT("M_LargeRed"),Crimson);
    auto* LargeOrange = MakeMaterial(TEXT("M_LargeOrange"),Amber,EContact::Facet);
    auto* Boss = MakeMaterial(TEXT("M_Boss"),Crimson,EContact::Boss);
    const FLinearColor Yellow(1.f,.84f,.012f);
    // Only the two Loot Bug meshes ignore the elite signal. Hoarders remain eligible.
    auto* Hoarder = MakeMaterial(TEXT("M_Hoarder"),Yellow,EContact::Regular);
    auto* Treasure = MakeMaterial(TEXT("M_Treasure"),Yellow,EContact::Regular,false);
    auto* Survey = MakeMaterial(TEXT("M_Survey"),Yellow,EContact::Facet);
    for (auto* M : {Treasure,Hoarder,Survey,Red,Orange,TinyRed,TinyOrange,Purple,LargeRed,LargeOrange,Boss})
        if (!Save(M)) return 1;
    FPalette Palette {
        MakeMesh(TEXT("SM_Blip"),Red,42.f), MakeMesh(TEXT("SM_Small"),TinyRed,26.f),
        MakeMesh(TEXT("SM_Large"),LargeRed,57.f), MakeMesh(TEXT("SM_Boss"),Boss,86.f,EShape::Sphere,true),
        MakeMesh(TEXT("SM_Fixed"),Purple,62.f,EShape::Pyramid), MakeMesh(TEXT("SM_Air"),Orange,42.f,EShape::Diamond),
        MakeMesh(TEXT("SM_TinyAir"),TinyOrange,26.f,EShape::Diamond), MakeMesh(TEXT("SM_HeavyAir"),LargeOrange,68.f,EShape::Diamond),
        MakeMesh(TEXT("SM_Infector"),Purple,88.f,EShape::Pyramid),
        MakeMesh(TEXT("SM_Ceiling"),Purple,62.f,EShape::Inverted),
        MakeMesh(TEXT("SM_Loot"),Treasure,26.f), MakeMesh(TEXT("SM_Gold"),Treasure,57.f),
        MakeMesh(TEXT("SM_Hoarder"),Hoarder,63.f),
        MakeMesh(TEXT("SM_Prospector"),Survey,56.f,EShape::Diamond),
        MakeMesh(TEXT("SM_Hive"),Purple,62.f,EShape::Pyramid),
        MakeMesh(TEXT("SM_Swarm"),Orange,42.f,EShape::Diamond)
    };
    for (auto* Mesh : {Palette.Normal,Palette.Small,Palette.Large,Palette.Boss,
                       Palette.Fixed,Palette.Air,Palette.TinyAir,Palette.HeavyAir,Palette.Infector,Palette.Ceiling,
                       Palette.Loot,Palette.Gold,Palette.Hoarder,Palette.Prospector,Palette.Hive,Palette.Swarm})
        if (!Mesh || !Save(Mesh)) return 1;

    auto* BP = Blueprint(TEXT("InitCave"));
    using K = UEdGraphSchema_K2;
    Field(BP, TEXT("Pool"), K::PC_Object, UTerrainScannerStaticMesh::StaticClass(), true);
    Field(BP, TEXT("Targets"), K::PC_Object, AFSDPawn::StaticClass(), true);
    Field(BP, TEXT("Kinds"), K::PC_Class, AActor::StaticClass(), true);
    Field(BP, TEXT("Symbols"), K::PC_Object, UStaticMesh::StaticClass(), true);
    Field(BP, TEXT("Candidates"), K::PC_Object, AActor::StaticClass(), true);
    Field(BP, TEXT("Pending"), K::PC_Object, AFSDPawn::StaticClass(), true);
    FEdGraphPinType Incoming;
    Incoming.PinCategory = K::PC_Object;
    Incoming.PinSubCategoryObject = AFSDPawn::StaticClass();
    Incoming.ContainerType = EPinContainerType::Set;
    check(FBlueprintEditorUtils::AddMemberVariable(BP, TEXT("Incoming"), Incoming));
    Field(BP, TEXT("OldCount"), K::PC_Int);
    Field(BP, TEXT("Bound"), K::PC_Object, AFSDPawn::StaticClass(), true);
    Field(BP, TEXT("EliteFlags"), K::PC_Boolean, nullptr, true);
    Field(BP, TEXT("ShowLoot"), K::PC_Boolean);
    Field(BP, TEXT("LootHeld"), K::PC_Boolean);
    Field(BP, TEXT("Offset"), K::PC_Int);
    Field(BP, TEXT("LastRefresh"), K::PC_Float);
    Field(BP, TEXT("Drawing"), K::PC_Object, UStaticMesh::StaticClass());
    Field(BP, TEXT("EnemyPath"), K::PC_String);
    Field(BP, TEXT("Scanner"), K::PC_Object, ATerrainScannerItem::StaticClass());
    Field(BP, TEXT("NextScan"), K::PC_Float);
    Field(BP, TEXT("Active"), K::PC_Int);
    Field(BP, TEXT("Reserve"), K::PC_Int);
    if (AdaptiveMode) Field(BP, TEXT("FrameCost"), K::PC_Float);
    Field(BP, TEXT("Cursor"), K::PC_Int);
    Field(BP, TEXT("NextWarm"), K::PC_Float);
    Field(BP, TEXT("Limit"), K::PC_Int);
    FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
    auto* G = BP->UbergraphPages[0];
    Timer(G, BeginPlay(G), TEXT("Refresh"), TEXT("0.008"));
    Refresh(G, Palette);
    FKismetEditorUtilities::CompileBlueprint(BP);
    return BP->Status != BS_Error && Save(BP) ? 0 : 1;
}
