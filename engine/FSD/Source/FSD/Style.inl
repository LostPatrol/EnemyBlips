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
    // Null is an explicit exclusion. Never match the Caretaker's patrol bots.
    Rule(nullptr,{TEXT("/ENE_FacilityCaretaker.ENE_FacilityCaretaker_C")});
    Rule(nullptr,{TEXT("/ENE_FacilityTentacle"),TEXT("/ENE_TerminatorTentacle")});
    Rule(P.Hive,{TEXT("/ENE_InsectSwarm_Spawner."),TEXT("/ENE_BoughWasp_Nest_")});
    Rule(P.Swarm,{TEXT("/ENE_InsectSwarm."),TEXT("/ENE_BoughWasp_Swarm.")});
    Rule(P.Small,{TEXT("/ENE_Woodlouse_Youngling.")});
    Rule(P.Loot,{TEXT("/LootBug/ENE_LootBug.ENE_LootBug_C")});
    Rule(P.Gold,{TEXT("/LootBug/ENE_LootBug_Gold.ENE_LootBug_Gold_C")});
    Rule(P.Hoarder,{TEXT("/Hoarder/ENE_Spider_Hoarder.ENE_Spider_Hoarder_C")});
    Rule(P.Prospector,{TEXT("/Prospector/ENE_Prospector.ENE_Prospector_C")});
    Rule(P.TinyAir,{TEXT("Shredder"),TEXT("Scrab"),TEXT("Jelly_Spawn"),TEXT("Jelly_Swarmer"),TEXT("Jellyfish/"),TEXT("Spider_Drone")});
    Rule(P.HeavyAir,{TEXT("JellyBreeder"),TEXT("Jelly_Breeder"),TEXT("PlagueBreeder"),TEXT("NaedocyteBreeder")});
    Rule(P.Large,{TEXT("Boss_HeavySpawn")});
    Rule(P.Boss,{TEXT("Spider_ExploderTank"),TEXT("BulkDetonator"),TEXT("Spider_Tank_Boss"),TEXT("Spider_Boss_"),TEXT("Dreadnought"),
                 TEXT("WalkingPlagueheart"),TEXT("HydraWeed_Core"),TEXT("InfectedMule")});
    Rule(P.Infector,{TEXT("/ShootingPlant/ENE_ShootingPlant.ENE_ShootingPlant_C"),
                     TEXT("/BarrageInfector/ENE_BarrageInfector.ENE_BarrageInfector_C")});
    Rule(P.Ceiling,{TEXT("CaveLeech")});
    Rule(P.Fixed,{TEXT("ShootingPlant"),TEXT("BarrageInfector"),TEXT("Spitball"),
                  TEXT("StabberVine"),TEXT("TentaclePlant"),TEXT("TentacleNode"),TEXT("PitJaw"),
                  TEXT("Turret"),TEXT("SniperTower"),TEXT("SpiderSpawner"),TEXT("BreedingNexus"),
                  TEXT("HydraWeed"),TEXT("Repulsion")});
    Rule(P.Boss,{TEXT("/ENE_Spider_Shooter_Queen."),TEXT("/ENE_Terminator."),TEXT("/ENE_Nemesis.")});
    Rule(P.Air,{TEXT("FlyingBug"),TEXT("Mactera"),TEXT("Bomber"),TEXT("Grabber"),TEXT("PatrolBot"),
                TEXT("FlyingRock"),TEXT("FlyingSmartRock"),TEXT("FlyingDrone"),TEXT("CaveAngel")});
    Rule(P.Small,{TEXT("Swarmer"),TEXT("Parasite"),TEXT("Larva"),TEXT("Spiderling"),TEXT("Spider_Spawn"),TEXT("EboniteSmall")});
    Rule(P.Large,{TEXT("Spider_Tank"),TEXT("ShieldTank"),TEXT("Spider_Charger"),
                  TEXT("Spider_Stalker"),TEXT("Spider_Stinger"),TEXT("Woodlouse"),TEXT("Shark"),TEXT("Oppressor"),TEXT("Praetorian")});
    Add(Next,P.Normal);
}

// Resolve the icon before filtering so only specific neutral classes are admitted.
FPin Eligible(UEdGraph* G, FPin Exec, FPin Pawn, FPin Attitude, const FPalette& P)
{
    auto* Class = Call(G,UGameplayStatics::StaticClass(),TEXT("GetObjectClass"));
    Wire(Pawn,Class,TEXT("Object"));
    auto* Kind = ArrayCall(G,TEXT("Array_AddUnique"),TEXT("Kinds"),Exec,Out(Class));
    auto* Resolve = Sequence(G,Then(Kind));
    auto* New = Branch(G,Resolve->GetThenPinGivenIndex(0),Math(G,TEXT("GreaterEqual_IntInt"),Out(Kind),Length(G,TEXT("Symbols"))));
    CacheSymbol(G,Then(New),Out(Class),P);
    auto* Id = Out(ArrayCall(G,TEXT("Array_Find"),TEXT("Kinds"),nullptr,Out(Class)));
    auto* Ready = Store(G,Resolve->GetThenPinGivenIndex(1),TEXT("Drawing"),At(G,TEXT("Symbols"),Id));
    auto* Icon = Read(G,TEXT("Drawing"));
    auto* Included = Branch(G,Ready,Valid(G,Icon));
    auto Matches = [&](UStaticMesh* Mesh) {
        auto* Test = Call(G,UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_ObjectObject"));
        Wire(Icon,Test,TEXT("A"));
        Pin(Test,TEXT("B"))->DefaultObject = Mesh;
        return Out(Test);
    };
    auto* IsLoot = Matches(P.Loot);
    auto* Allowed = Math(G,TEXT("BooleanOR"),Matches(P.Gold),Matches(P.Prospector));
    auto* Hostile = Math(G,TEXT("EqualEqual_ByteByte"),Attitude,nullptr,TEXT("2"));
    auto* Neutral = Math(G,TEXT("EqualEqual_ByteByte"),Attitude,nullptr,TEXT("1"));
    auto* Bees = Math(G,TEXT("BooleanOR"),Matches(P.Hive),Matches(P.Swarm));
    auto* Special = Math(G,TEXT("BooleanOR"),Allowed,Math(G,TEXT("BooleanOR"),IsLoot,Bees));
    auto* Show = Math(G,TEXT("BooleanOR"),Hostile,Math(G,TEXT("BooleanAND"),Neutral,Special));
    auto* Enabled = Math(G,TEXT("BooleanOR"),Read(G,TEXT("ShowLoot")),Math(G,TEXT("Not_PreBool"),IsLoot));
    return Then(Branch(G,Then(Included),Math(G,TEXT("BooleanAND"),Show,Enabled)));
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
    auto* Id = Out(ArrayCall(G,TEXT("Array_Find"),TEXT("Kinds"),nullptr,Out(Class)));
    auto* Resolved = Store(G,Then(Bind),TEXT("Drawing"),At(G,TEXT("Symbols"),Id));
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
    auto* Ground = Math(G,TEXT("BooleanOR"),IsMesh(P.Hive),Math(G,TEXT("BooleanOR"),IsMesh(P.Fixed),IsMesh(P.Infector)));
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
    // Read the live pawn state, not its class suffix. Update GPU data only on transitions.
    auto* Effects = Sequence(G,Seq->GetThenPinGivenIndex(1));
    auto* Previous = At(G,TEXT("EliteFlags"),Index);
    auto* Elite = Out(Call(G,AFSDPawn::StaticClass(),TEXT("IsElite"),nullptr,Target));
    auto* Changed = Branch(G,Effects->GetThenPinGivenIndex(0),Math(G,TEXT("BooleanXOR"),Elite,Previous));
    auto* Remember = ArrayCall(G,TEXT("Array_Set"),TEXT("EliteFlags"),Then(Changed));
    Wire(Index,Remember,TEXT("Index"));
    Wire(Elite,Remember,TEXT("Item"));
    auto* Write = Call(G,UPrimitiveComponent::StaticClass(),TEXT("SetCustomPrimitiveDataFloat"),Then(Remember),Blip);
    auto* Value = Call(G,UKismetMathLibrary::StaticClass(),TEXT("SelectFloat"));
    Pin(Value,TEXT("A"))->DefaultValue = TEXT("1.0");
    Pin(Value,TEXT("B"))->DefaultValue = TEXT("0.0");
    Wire(Elite,Value,TEXT("bPickA"));
    Wire(Out(Value),Write,TEXT("Value"));
    auto* IsBoss = Call(G,UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_ObjectObject"));
    Wire(Current,IsBoss,TEXT("A"));
    Pin(IsBoss,TEXT("B"))->DefaultObject = P.Boss;
    auto* IsHoarder = Call(G,UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_ObjectObject"));
    Wire(Current,IsHoarder,TEXT("A"));
    Pin(IsHoarder,TEXT("B"))->DefaultObject = P.Hoarder;
    auto* Pulse = Branch(G,Effects->GetThenPinGivenIndex(1),Math(G,TEXT("BooleanOR"),Out(IsBoss),Out(IsHoarder)));
    auto* Clock = Out(Call(G,UGameplayStatics::StaticClass(),TEXT("GetTimeSeconds")));
    auto* Sin = Call(G,UKismetMathLibrary::StaticClass(),TEXT("Sin"));
    Wire(Math(G,TEXT("Multiply_FloatFloat"),Clock,nullptr,TEXT("5.235988")),Sin,TEXT("A"));
    auto* Size = Math(G,TEXT("Add_FloatFloat"),Math(G,TEXT("Multiply_FloatFloat"),Out(Sin),nullptr,TEXT("0.22")),nullptr,TEXT("1.0"));
    auto* Vec = Call(G,UKismetMathLibrary::StaticClass(),TEXT("MakeVector"));
    for (auto Axis : {TEXT("X"),TEXT("Y"),TEXT("Z")}) Wire(Size,Vec,Axis);
    auto* Scale = Call(G,USceneComponent::StaticClass(),TEXT("SetWorldScale3D"),Then(Pulse),Blip);
    Wire(Out(Vec),Scale,TEXT("NewScale"));
}
