// SPDX-License-Identifier: Apache-2.0
// Walk a capsule back and forth over a 15 cm kerb with the character controllers of Rapier and Jolt: node kerb.mjs. `lo` and `hi` are the
// lowest and highest position of the feet in metres (0 and 0.15 are ideal), `reach` is how far along x the walk came (10 is ideal), and `vy`
// is the downward push per tick that Rapier's controller is given.
import R from '@dimforge/rapier3d-deterministic-compat'; import init from './node_modules/jolt-physics/dist/jolt-physics.wasm-compat.js'; await R.init(); const J=await init();
const path=s=>Math.floor(s/300)%2?-1:1;
function rap(ground,vy,ghost){const w=new R.World({x:0,y:-9.81,z:0}); if(ground==='half')w.createCollider(new R.ColliderDesc(new R.HalfSpace({x:0,y:1,z:0})));else w.createCollider(R.ColliderDesc.cuboid(ground,.5,ground).setTranslation(6,-.5,10));
w.createCollider(R.ColliderDesc.cuboid(1,.075,10).setTranslation(6,.075,10));
const k=w.createCharacterController(0.02);k.enableAutostep(.35,.2,false);k.enableSnapToGround(.3);
const b=w.createRigidBody(R.RigidBodyDesc.kinematicPositionBased().setTranslation(3,.87,10)),c=w.createCollider(R.ColliderDesc.capsule(.55,.3),b);
let lo=9,hi=0,maxx=0,fall=0;for(let s=0;s<600;s++){k.computeColliderMovement(c,{x:path(s)*1.4/60,y:vy,z:0});const m=k.computedMovement(),p=b.translation();b.setNextKinematicTranslation({x:p.x+m.x,y:p.y+m.y,z:p.z+m.z});w.step();const q=b.translation();lo=Math.min(lo,q.y);hi=Math.max(hi,q.y);maxx=Math.max(maxx,q.x)}
console.log('rapier ground',ground,'vy',vy,'lo',(lo-.85).toFixed(3),'hi',(hi-.85).toFixed(3),'reach',maxx.toFixed(2),'(ideal 10)');}
for(const g of [400,50,10,'half'])for(const v of [-.1,-.03,-.003])rap(g,v);
function jolt(ground){const st=new J.JoltSettings();st.mMaxWorkerThreads=0;const pair=new J.ObjectLayerPairFilterTable(2);pair.EnableCollision(0,1);const bp=new J.BroadPhaseLayerInterfaceTable(2,1),L=new J.BroadPhaseLayer(0);bp.MapObjectToBroadPhaseLayer(0,L);bp.MapObjectToBroadPhaseLayer(1,L);st.mObjectLayerPairFilter=pair;st.mBroadPhaseLayerInterface=bp;st.mObjectVsBroadPhaseLayerFilter=new J.ObjectVsBroadPhaseLayerFilterTable(bp,1,pair,2);const j=new J.JoltInterface(st),sys=j.GetPhysicsSystem(),B=sys.GetBodyInterface(),O=new J.Quat(0,0,0,1);
const fx=(x,y,z,a,b,c)=>B.CreateAndAddBody(new J.BodyCreationSettings(new J.BoxShape(new J.Vec3(a,b,c),.01),new J.RVec3(x,y,z),O,J.EMotionType_Static,0),0);fx(6,-.5,10,ground,.5,ground);fx(6,.075,10,1,.075,10);
const s=new J.CharacterVirtualSettings();s.mShape=new J.CapsuleShape(.55,.3);const c=new J.CharacterVirtual(s,new J.RVec3(3,.87,10),O,sys),all=[new J.DefaultBroadPhaseLayerFilter(j.GetObjectVsBroadPhaseLayerFilter(),1),new J.DefaultObjectLayerFilter(j.GetObjectLayerPairFilter(),1),new J.BodyFilter(),new J.ShapeFilter()],g=new J.Vec3(0,-9.81,0),up=new J.ExtendedUpdateSettings();
let lo=9,hi=0,mx=0;for(let k=0;k<600;k++){const gr=c.GetGroundState()===J.EGroundState_OnGround;c.SetLinearVelocity(new J.Vec3(path(k)*1.4,gr?0:c.GetLinearVelocity().GetY()-9.81/60,0));c.ExtendedUpdate(1/60,g,up,...all,j.GetTempAllocator());const p=c.GetPosition();lo=Math.min(lo,p.GetY());hi=Math.max(hi,p.GetY());mx=Math.max(mx,p.GetX())}
console.log('jolt ground',ground,'lo',(lo-.85).toFixed(3),'hi',(hi-.85).toFixed(3),'reach',mx.toFixed(2));}
for(const g of [400,50,10])jolt(g);process.exit(0)
