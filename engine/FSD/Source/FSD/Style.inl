// Resolve once per pawn class. More specific rules precede family matches.
// A missing rule always falls back to the ordinary red contact.
void CacheSymbol(UEdGraph* G, FPin Exec, FPin Class, const FPalette& P)
{
    auto* Soft = Call(G, UKismetSystemLibrary::StaticClass(), TEXT("Conv_ClassToSoftClassReference"));
    Wire(Class,Soft,TEXT("Class"));
    auto* Path = Call(G, UKismetSystemLibrary::StaticClass(), TEXT("Conv_SoftClassReferenceToString"));
    Wire(Out(Soft),Path,TEXT("SoftClassReference"));
    auto* Next = Store(G,Exec,TEXT("EnemyPath"),Out(Path));
    auto Add = [&](FPin Start, UStaticMesh* Icon) {
        auto* Append = ArrayCall(G,TEXT("Array_Add"),TEXT("Symbols"),Start);
        Pin(Append,TEXT("NewItem"))->DefaultObject = Icon;
    };
    auto Rule = [&](UStaticMesh* Icon, std::initializer_list<const TCHAR*> Fragments) {
        for (const TCHAR* Fragment : Fragments) {
            auto* Match = Call(G,UKismetStringLibrary::StaticClass(),TEXT("Contains"));
            Wire(Read(G,TEXT("EnemyPath")),Match,TEXT("SearchIn"));
            Pin(Match,TEXT("Substring"))->DefaultValue = Fragment;
            auto* Test = Branch(G,Next,Out(Match));
            Add(Then(Test),Icon);
            Next = Else(Test);
        }
    };
    Rule(P.TinyAir,{TEXT("Shredder"),TEXT("Scrab"),TEXT("Jelly_Spawn"),TEXT("Jelly_Swarmer"),TEXT("Jellyfish/"),TEXT("Spider_Drone")});
    Rule(P.HeavyAir,{TEXT("JellyBreeder"),TEXT("Jelly_Breeder"),TEXT("PlagueBreeder"),TEXT("NaedocyteBreeder")});
    Rule(P.Large,{TEXT("Boss_HeavySpawn")});
    Rule(P.Boss,{TEXT("Spider_Tank_Boss"),TEXT("Spider_Boss_"),TEXT("Dreadnought"),TEXT("ENE_Caretaker"),
                 TEXT("WalkingPlagueheart"),TEXT("HydraWeed_Core"),TEXT("InfectedMule")});
    Rule(P.Infector,{TEXT("/ShootingPlant/ENE_ShootingPlant.ENE_ShootingPlant_C"),
                     TEXT("/BarrageInfector/ENE_BarrageInfector.ENE_BarrageInfector_C")});
    Rule(P.Ceiling,{TEXT("CaveLeech")});
    Rule(P.Fixed,{TEXT("ShootingPlant"),TEXT("BarrageInfector"),TEXT("Spitball"),
                  TEXT("StabberVine"),TEXT("TentaclePlant"),TEXT("TentacleNode"),TEXT("PitJaw"),
                  TEXT("Turret"),TEXT("SniperTower"),TEXT("SpiderSpawner"),TEXT("BreedingNexus"),
                  TEXT("HydraWeed"),TEXT("TerminatorTentacle"),TEXT("Repulsion"),TEXT("InsectSwarm_Spawner")});
    Rule(P.HeavyAir,{TEXT("Terminator"),TEXT("Nemesis")});
    Rule(P.Air,{TEXT("FlyingBug"),TEXT("Mactera"),TEXT("Bomber"),TEXT("Grabber"),TEXT("PatrolBot"),
                TEXT("FlyingRock"),TEXT("FlyingSmartRock"),TEXT("Prospector"),TEXT("FlyingDrone"),TEXT("CaveAngel")});
    Rule(P.Small,{TEXT("Swarmer"),TEXT("Parasite"),TEXT("Larva"),TEXT("Spiderling"),TEXT("Spider_Spawn"),TEXT("EboniteSmall")});
    Rule(P.Large,{TEXT("Spider_Tank"),TEXT("ShieldTank"),TEXT("ExploderTank"),TEXT("Spider_Charger"),
                  TEXT("Spider_Stalker"),TEXT("Spider_Stinger"),TEXT("Spider_Shooter_Queen"),TEXT("Woodlouse"),TEXT("Shark"),TEXT("Oppressor"),TEXT("Praetorian"),TEXT("BulkDetonator")});
    Add(Next,P.Normal);
}

// Keep the pulse in world scale. Reset recycled boss slots before reusing them.
void Style(UEdGraph* G, FPin Exec, FPin Blip, FPin Index, FPin Target, const FPalette& P)
{
    // Slots only need classification on reassignment. Pulse independently.
    auto* Seq = Sequence(G,Exec);
    auto* Old = At(G,TEXT("Bound"),Index);
    auto* Reused = Branch(G,Seq->GetThenPinGivenIndex(0),Math(G,TEXT("EqualEqual_ObjectObject"),Old,Target));
    auto* Bind = ArrayCall(G,TEXT("Array_Set"),TEXT("Bound"),Else(Reused));
    Wire(Index,Bind,TEXT("Index"));
    Wire(Target,Bind,TEXT("Item"));
    auto* Class = Call(G,UGameplayStatics::StaticClass(),TEXT("GetObjectClass"));
    Wire(Target,Class,TEXT("Object"));
    auto* Kind = ArrayCall(G,TEXT("Array_AddUnique"),TEXT("Kinds"),Then(Bind),Out(Class));
    auto* Resolve = Sequence(G,Then(Kind));
    auto* New = Branch(G,Resolve->GetThenPinGivenIndex(0),Math(G,TEXT("GreaterEqual_IntInt"),Out(Kind),Length(G,TEXT("Symbols"))));
    CacheSymbol(G,Then(New),Out(Class),P);
    auto* Id = Out(ArrayCall(G,TEXT("Array_Find"),TEXT("Kinds"),nullptr,Out(Class)));
    auto* Resolved = Store(G,Resolve->GetThenPinGivenIndex(1),TEXT("Drawing"),At(G,TEXT("Symbols"),Id));
    auto* Icon = Read(G,TEXT("Drawing"));
    auto* Current = Read(G,TEXT("StaticMesh"),UStaticMeshComponent::StaticClass(),Blip);
    // Re-evaluate orientation on every reassignment, including identical meshes.
    auto* Apply = Sequence(G,Resolved);
    auto IsMesh = [&](UStaticMesh* Mesh) {
        auto* Test = Call(G,UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_ObjectObject"));
        Wire(Icon,Test,TEXT("A"));
        Pin(Test,TEXT("B"))->DefaultObject = Mesh;
        return Out(Test);
    };
    auto* Ground = Math(G,TEXT("BooleanOR"),IsMesh(P.Fixed),IsMesh(P.Infector));
    auto* SurfaceAxis = Call(G,UKismetMathLibrary::StaticClass(),TEXT("MakeRotFromZ"));
    Wire(Out(Call(G,AActor::StaticClass(),TEXT("GetActorUpVector"),nullptr,Target)),SurfaceAxis,TEXT("Z"));
    auto* Rotation = Call(G,UKismetMathLibrary::StaticClass(),TEXT("SelectRotator"));
    Wire(Out(SurfaceAxis),Rotation,TEXT("A"));
    Wire(Ground,Rotation,TEXT("bPickA"));
    auto* Orient = Call(G,USceneComponent::StaticClass(),TEXT("K2_SetWorldRotation"),Apply->GetThenPinGivenIndex(0),Blip);
    Wire(Out(Rotation),Orient,TEXT("NewRotation"));
    auto* Same = Branch(G,Apply->GetThenPinGivenIndex(1),Math(G,TEXT("EqualEqual_ObjectObject"),Current,Icon));
    auto* Change = Call(G,UStaticMeshComponent::StaticClass(),TEXT("SetStaticMesh"),Else(Same),Blip);
    Wire(Icon,Change,TEXT("NewMesh"));
    auto* Reset = Call(G,USceneComponent::StaticClass(),TEXT("SetWorldScale3D"),Then(Change),Blip);
    Pin(Reset,TEXT("NewScale"))->DefaultValue = TEXT("1,1,1");
    auto* IsBoss = Call(G,UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_ObjectObject"));
    Wire(Current,IsBoss,TEXT("A"));
    Pin(IsBoss,TEXT("B"))->DefaultObject = P.Boss;
    auto* Pulse = Branch(G,Seq->GetThenPinGivenIndex(1),Out(IsBoss));
    auto* Clock = Out(Call(G,UGameplayStatics::StaticClass(),TEXT("GetTimeSeconds")));
    auto* Sin = Call(G,UKismetMathLibrary::StaticClass(),TEXT("Sin"));
    Wire(Math(G,TEXT("Multiply_FloatFloat"),Clock,nullptr,TEXT("5.235988")),Sin,TEXT("A"));
    auto* Size = Math(G,TEXT("Add_FloatFloat"),Math(G,TEXT("Multiply_FloatFloat"),Out(Sin),nullptr,TEXT("0.22")),nullptr,TEXT("1.0"));
    auto* Vec = Call(G,UKismetMathLibrary::StaticClass(),TEXT("MakeVector"));
    for (auto Axis : {TEXT("X"),TEXT("Y"),TEXT("Z")}) Wire(Size,Vec,Axis);
    auto* Scale = Call(G,USceneComponent::StaticClass(),TEXT("SetWorldScale3D"),Then(Pulse),Blip);
    Wire(Out(Vec),Scale,TEXT("NewScale"));
}
