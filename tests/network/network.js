async function scenario(ctx) {
 const p=ctx.peer, installed=!!cfg.install[role]?.package;
 const path='/Game/EnemyBlips/InitCave.InitCave_C';
 const init=installed?call(statics,'GetActorOfClass',p.pc,load(path)):null;
 if(installed){
   assert(!!name(init)&&get(init,'Active')===0,'closed at start',name(init));
 }else assert(!name(StaticFindObject(path)),'not installed',role);
 await wait(4200);
 const cls=asset('Praetorian').split('.').pop();
 const alive=x=>name(x)&&attempt(()=>CallFunction(CallFunction(x,'GetHealthComponent'),'IsAlive'));
 const targets=()=>actors(cls).filter(alive);
 const previous=targets().map(name);
 await sync('beforeSpawn');
 let group=[];
 if(host){
   const type=load(asset('Praetorian'));
   for(let j=0;j<3;j++)group.push(spawn(p,type,add(pos(p.pawn),[560,(j-1)*340,200])));
   log('hostSpawn',{units:group.map(pos)});
 }
 const observed=await until(()=>{const a=targets().filter(x=>!previous.includes(name(x)));return a.length>=3&&a},'three new praetorians',15000,100);
 const ids=observed.map(name);
 log('replicated',{ids,points:observed.map(pos)});
 await sync('replicated');
 async function scan(show){
   const pressing=windowEvent({op:'key',code:9,ms:3000});
   const item=await until(()=>actors('TerrainScannerItem').find(x=>get(x,'IsLookingAtMap')),'open',5000,70);
   await wait(970);
   const active=get(init,'Active'), units=get(init,'Bound').slice(0,active),pool=get(init,'Pool');
   const matches=[];
   for(let i=0;i<active;i++){
     const x=units[i];
     if(!ids.includes(name(x)))continue;
     const parent=CallFunction(pool[i],'GetAttachParent');
     matches.push({id:name(x),mesh:name(get(pool[i],'StaticMesh')),root:!!name(parent)&&name(parent)===name(CallFunction(x,'K2_GetRootComponent')),error:distance(CallFunction(pool[i],'K2_GetComponentLocation'),CallFunction(x,'K2_GetActorLocation'))});
   }
   assert(get(item,'IsLookingAtMap')&&(show?new Set(matches.map(x=>x.id)).size>=3&&matches.every(x=>x.root&&x.error<1&&/SM_Large/.test(x.mesh)):!matches.length),'scanner '+show,{active,matches});
   __umgDispatchAsync(system,'ExecuteConsoleCommand',p.pc,'Shot showui',p.pc);
   await pressing;
   await until(()=>!get(item,'IsLookingAtMap')&&get(init,'Active')===0,'closed',5000);
   await wait(300);
   const left=get(init,'Pool').filter(c=>name(CallFunction(c,'GetAttachParent'))).length;
   assert(!left,'unbound',left);
 }
 for(const viewer of ['Guest','Host']){
    if(role===viewer&&installed)await scan(true);
    await sync('seen'+viewer);
 }
 if(host)for(const x of group)if(alive(x))call(CallFunction(x,'GetHealthComponent'),'Kill',p.pawn);
 await until(()=>!observed.some(alive),'deaths replicated',12000,100);
 assert(!observed.some(alive),'removed on peer',ids.length);
 await sync('dead');
 for(const viewer of ['Guest','Host']){
    if(role===viewer&&installed)await scan(false);
    await sync('gone'+viewer);
 }
 assert(team(p).length===2,'still connected',team(p).map(label));
}
