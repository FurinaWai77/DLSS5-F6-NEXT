"""Generate a dense third-person meadow and the F6 host colour/depth/motion stream."""

import argparse
from contextlib import nullcontext
import json
from pathlib import Path

import moderngl
import numpy as np
from PIL import Image


TAU = 2 * np.pi
GRASS = 10000
TURN_START_DEGREES = -24
TURN_DEGREES_PER_SECOND = 30


def terrain(x, z):
    radius = np.hypot(x, z)
    return (.45*np.sin(.19*x+.08*z)+.35*np.sin(.23*z-.1*x))*np.minimum(radius/8, 1) + np.clip((radius-12)/17,0,1)*(2.2+1.8*np.cos(.16*z+.05*x))


def camera(phase, aspect, advance=0.):
    eye = np.array([3.65*np.sin(phase), 1.89, -3.65*np.cos(phase)])
    forward = np.array([0.,1.02,0.])-eye
    forward /= np.linalg.norm(forward)
    eye[2] += advance
    right = np.cross([0,1,0],forward); right /= np.linalg.norm(right)
    view = np.eye(4); view[:3,:3] = [right,np.cross(forward,right),-forward]; view[:3,3] = -view[:3,:3]@eye
    focal = 1/np.tan(np.radians(47)/2)
    return (np.array([[focal/aspect,0,0,0],[0,focal,0,0],[0,0,-180.1/179.9,-36/179.9],[0,0,-1,0]])@view).astype('f4')


def forward_turn_yaw(frame):
    return np.radians(TURN_START_DEGREES + TURN_DEGREES_PER_SECOND * frame / 30)


def scene_pose(path, frame, frames, aspect):
    if path in ('forward', 'forward-turn'):
        progress = -1.2 + 0.06 * frame
        yaw = forward_turn_yaw(frame) if path == 'forward-turn' else 0.
        return camera(yaw, aspect, progress), progress
    return camera(TAU*frame/frames, aspect), 0.


class Mesh:
    def __init__(self):
        self.vertices, self.indices, self.count = [], [], 0

    def add(self, points, triangles, rgb, surface, bend=0., phase=0.):
        points = np.asarray(points).reshape(-1,3); data = np.empty((len(points),9),'f4')
        data[:,:3], data[:,3:6] = points, np.asarray(rgb)/255
        data[:,6],data[:,7],data[:,8] = bend,phase,surface
        self.vertices.append(data); self.indices.append(self.count+np.asarray(triangles,dtype='u4').ravel()); self.count += len(points)

    def rings(self, levels, color, surface, segments=14):
        angle=np.arange(segments)*TAU/segments; radial=np.stack((np.cos(angle),np.sin(angle)),axis=1)
        coords,shades=[],[]
        for idx,(x,y,z,rx,rz) in enumerate(levels):
            coords.extend(np.column_stack((x+rx*radial[:,0],np.full(segments,y),z+rz*radial[:,1])))
            shade=.82+.14*(.4*radial[:,0]-.92*radial[:,1])+.11*idx/max(1,len(levels)-1)
            shades.extend(shade[:,None]*color)
        strip=np.arange(segments*(len(levels)-1)).reshape(-1,segments); other=np.roll(strip,-1,axis=1)
        self.add(coords,np.stack((strip,other,other+segments,strip,other+segments,strip+segments),axis=-1),shades,surface)

    def oval(self, center, size, color, surface, n=12, bands=6):
        x,y,z=center; rx,ry,rz=size
        self.rings([(x,y-ry*np.cos(a),z,rx*np.sin(a),rz*np.sin(a)) for a in np.linspace(0,np.pi,bands+1)],color,surface,n)


def character(mesh):
    azure,lilac,ivory,gold,dark,skin=(80,127,177),(164,175,227),(226,229,241),(225,192,119),(44,58,83),(251,219,205)
    def robes(levels,color):
        mesh.rings([(0,y,z,wide,deep) for y,z,wide,deep in levels],color,2,24)
    for side in (-1,1):
        x=side*.107
        mesh.rings([(x,.075,0,.059,.083),(x,.24,0,.068,.069),(x,.60,0,.061,.063),(x,.99,0,.085,.089)],dark,2)
        mesh.oval((x,.064,.054),(.075,.067,.15),ivory,2)
    robes([(.72,-.01,.32,.23),(.86,0,.34,.21),(1.16,0,.14,.12),(1.35,0,.19,.14),(1.46,0,.19,.11)],ivory)
    robes([(.76,-.01,.34,.232),(.82,-.01,.34,.225),(.99,0,.25,.16),(1.15,0,.145,.123)],azure)
    robes([(.76,-.01,.343,.235),(.78,-.01,.344,.235)],gold)
    robes([(1.09,0,.181,.143),(1.15,0,.155,.126)],dark)
    mesh.oval((0,1.49,0),(.078,.13,.078),skin,2);mesh.oval((0,1.697,.014),(.186,.223,.157),skin,2,24,12)
    mesh.oval((0,1.772,-.022),(.201,.179,.17),azure,2,24,10)
    for side in (-1,1):
        mesh.rings([(side*.20,1.39,0,.086,.087),(side*.26,1.20,.018,.073,.073),(side*.295,1.04,.043,.046,.05)],ivory,2)
        mesh.oval((side*.295,.99,.044),(.044,.074,.045),skin,2)
        mesh.oval((side*.076,1.707,.156),(.043,.018,.009),dark,2);mesh.oval((side*.076,1.705,.164),(.023,.016,.007),(108,190,215),2)
        for petal in range(5):
            ang=petal*TAU/5;mesh.oval((side*.181+.034*np.cos(ang),1.805+.034*np.sin(ang),-.075),(.03,.03,.027),ivory,2,8,4)
        for strand in range(4):
            x=side*(.085+.026*strand)
            mesh.rings([(x*.7,1.84,-.053,.073,.077),(x,1.62,-.117,.084,.087),(x+side*.035,1.35,-.160,.077,.053),
                        (x+side*(.10-.015*strand),1.02,-.18,.064,.049),(x+side*.137,.73+strand*.027,-.155,.047,.04),
                        (x+side*.085,.46+strand*.055,-.13,.002,.002)],np.array(azure)*(.79+strand*.1),2,9)
        mesh.rings([(side*.13,1.78,.107,.086,.068),(side*.15,1.54,.128,.049,.039),(side*.16,1.39,.115,.005,.005)],azure,2)
        mesh.rings([(side*.13,1.14,-.085,.074,.039),(side*.22,.82,-.14,.10,.05),(side*.26,.58,-.14,.062,.032),(side*.27,.48,-.12,.004,.003)],lilac,2)
    mesh.oval((0,1.787,-.173),(.11,.037,.021),ivory,2);mesh.oval((0,1.36,.14),(.041,.055,.022),gold,2)


def meadow():
    rng=np.random.default_rng(67119); mesh=Mesh(); coords=np.linspace(-105,105,161);xx,zz=np.meshgrid(coords,coords)
    ground=terrain(xx,zz)+np.clip((np.hypot(xx,zz)-24)/34,0,1)*(4+3*np.sin(.10*xx+.3)*np.cos(.11*zz))
    grid=np.arange(xx.size).reshape(xx.shape)[:-1,:-1].ravel(); span=len(coords)
    triangles=np.stack([grid,grid+1,grid+span,grid+1,grid+span+1,grid+span],axis=1)
    shades=(1+.04*np.sin(xx*.8)+.045*np.cos(zz*.66))[...,None]*np.array([50,105,65])
    mesh.add(np.stack((xx,ground,zz),axis=-1),triangles,shades.reshape(-1,3),1)
    for angle in np.linspace(0,TAU,42,endpoint=False):
        dist=rng.uniform(33,64); x,z=dist*np.cos(angle),dist*np.sin(angle)
        wide=rng.uniform(3.4,7.5); top=terrain(x,z)+rng.uniform(6,16)
        mesh.rings([(x,-1,z,wide,wide),(x+.6,top-.9,z,wide*.80,wide*.67),(x+.3,top,z,wide*.66,wide*.60)],rng.uniform([70,92,110],[101,120,137]),3,8)
        mesh.oval((x+.3,top,z),(wide*.72,.90,wide*.68),(78,122,98),1,10,4)
    for _ in range(118):
        angle=rng.uniform(0,TAU);dist=rng.uniform(13,43);x,z=dist*np.cos(angle),dist*np.sin(angle);floor=terrain(x,z);h=rng.uniform(3.1,6.9)
        mesh.rings([(x,floor,z,.32,.27),(x+.15,floor+h*.52,z,.21,.2),(x+.51,floor+h,z,.084,.09)],(94,87,70),1,9)
        for canopy in range(5):
            off=rng.normal(0,.70,2);c=rng.choice([[61,113,87],[74,125,98],[94,128,75],[123,138,78],[49,104,106]])
            mesh.oval((x+off[0],floor+h+rng.uniform(-.45,.55),z+off[1]),(1.7+canopy*.12,.92,1.8),c,1,11,5)
    for _ in range(96):
        angle=rng.uniform(0,TAU);dist=rng.uniform(3,17);x,z=dist*np.cos(angle),dist*np.sin(angle);size=rng.uniform(.19,.72)
        mesh.oval((x,terrain(x,z)+.09,z),(size,.5*size,.7*size),rng.uniform([89,99,102],[129,131,128]),3,9,4)
    character(mesh)
    angle=rng.uniform(0,TAU,16500);dist=np.r_[np.sqrt(rng.random(10300))*7.7,np.sqrt(rng.uniform(7.7**2,22**2,6200))]
    roots=np.repeat(np.stack([dist*np.cos(angle),dist*np.sin(angle)],axis=1),7,axis=0)+rng.normal(0,.064,(16500*7,2))
    x,z=roots.T; count=len(x);height=rng.uniform(.21,.54,count);width=rng.uniform(.014,.037,count);direction=rng.uniform(0,TAU,count)
    levels=np.array([0,0,.54,.54,1]);sides=np.array([-1,1,-.65,.65,0]);bend=height[:,None]*levels**2
    base=np.stack((x,terrain(x,z)-.035,z),axis=1)[:,None,:];axis=np.stack((np.cos(direction),np.zeros(count),np.sin(direction)),axis=1)
    points=base+axis[:,None,:]*width[:,None,None]*sides[None,:,None]+np.array([0.,1.,0.])*height[:,None,None]*levels[None,:,None]
    points[:,:,0]+=bend*np.sin(direction)[:,None]*.31;points[:,:,2]+=bend*np.cos(direction)[:,None]*.31
    patch=.5+.25*np.sin(x*.84+z*.35)+.25*np.sin(z*1.22-x*.35);bright=(.87+.24*patch+rng.uniform(-.08,.08,count))[:,None,None]
    colors=bright*(np.array([30,81,51])[None,None,:]+levels[None,:,None]*np.array([29,49,19])[None,None,:]);phase=x*.97+z*.64+rng.uniform(-.32,.32,count)
    mesh.add(points,5*np.arange(count)[:,None]+[0,1,2,1,3,2,2,3,4],colors.reshape(-1,3),np.repeat(np.arange(count)+GRASS,5),bend.ravel(),np.repeat(phase,5))
    for _ in range(57):
        angle=rng.uniform(0,TAU);dist=rng.uniform(2.2,12);patchx,patchz=dist*np.cos(angle),dist*np.sin(angle)
        for _ in range(28):
            x,z=rng.normal((patchx,patchz),(.43,.29));y=terrain(x,z)+rng.uniform(.30,.53);size=rng.uniform(.04,.075)
            angles=np.arange(10)*TAU/10;tips=size*np.tile([1,.39],5)
            petals=np.column_stack((x+tips*np.cos(angles),y+tips*.33,z+tips*np.sin(angles)))
            mesh.add(np.vstack(([x,y-.012,z],petals)),[[0,1+idx,1+(idx+1)%10] for idx in range(10)],rng.uniform([113,151,220],[152,191,255]),4,.15,x+z*.6)
    return mesh,roots


VERTEX = '''#version 330
in vec3 position, colour; in float bend, phase, id;
uniform mat4 current, previous; uniform float time, oldtime, actorCurrent, actorPrevious;
out vec3 tint; out vec4 oldClip; out vec3 world; flat out float surface;
vec3 gust(float t){return bend*vec3(.24,0,.13)*(sin(4*t+phase)+.28*sin(7*t+phase*1.6));}
void main(){vec3 now=position;vec3 before=position;if(id==2.){now.z+=actorCurrent;before.z+=actorPrevious;}world=now+gust(time);gl_Position=current*vec4(world,1);oldClip=previous*vec4(before+gust(oldtime),1);tint=colour;surface=id;}
'''
FRAGMENT = '''#version 330
in vec3 tint,world; in vec4 oldClip; flat in float surface; uniform vec2 size;
layout(location=0) out vec4 rgb; layout(location=1) out vec4 guides;
void main(){vec2 old=(oldClip.xy/oldClip.w*.5+.5)*size;
 float fog=smoothstep(10.,66.,1./gl_FragCoord.w)*.72;
 float shadow=(surface==1.||surface>=10000.) ? .84+.16*smoothstep(.05,1.2,length(world.xz)) : 1.;
 rgb=vec4(mix(tint*shadow,vec3(.43,.57,.68),fog),1);guides=vec4(.1*gl_FragCoord.w,(old-gl_FragCoord.xy)*vec2(1,-1),surface);}
'''


def render(folder, width, height, frames, surface_ids=False, path='orbit', frozen_wind=False):
    ctx=moderngl.create_standalone_context(); program=ctx.program(vertex_shader=VERTEX,fragment_shader=FRAGMENT)
    mesh,roots=meadow(); vertices=ctx.buffer(np.concatenate(mesh.vertices).tobytes());indices=ctx.buffer(np.concatenate(mesh.indices).tobytes())
    vao=ctx.vertex_array(program,[(vertices,'3f 3f 1f 1f 1f','position','colour','bend','phase','id')],indices)
    scale=3; extent=(width*scale,height*scale)
    colour=ctx.texture(extent,4,dtype='f1');guides=ctx.texture(extent,4,dtype='f4')
    target=ctx.framebuffer([colour,guides],ctx.depth_renderbuffer(extent));target.use();ctx.enable(moderngl.DEPTH_TEST)
    program['size'].value=extent; folder.mkdir(parents=True,exist_ok=True)
    coverage=[]; actor=[]; revealed=0; last_ids=None; yy,xx=np.indices((height,width));aspect=width/height
    matrices=[]; actor_positions=[]
    with (folder/'grass-input.bin').open('xb') as stream, ((folder/'surface-ids.u32').open('xb') if surface_ids else nullcontext()) as labels:
        for frame in range(frames):
            step = TAU/frames if path == 'orbit' else 1/30
            phase,oldphase = (0.,0.) if frozen_wind else (step*frame,step*(frame-1))
            cur, actor_position=scene_pose(path,frame,frames,aspect)
            prev, previous_actor_position=scene_pose(path,frame-1,frames,aspect)
            matrices.append(cur.tolist())
            actor_positions.append(actor_position)
            program['current'].write(cur.T.copy().tobytes());program['previous'].write(prev.T.copy().tobytes())
            program['actorCurrent'].value=actor_position
            program['actorPrevious'].value=previous_actor_position
            program['time'].value=phase;program['oldtime'].value=oldphase
            target.clear(0,0,0,0);vao.render()
            image=np.frombuffer(colour.read(),np.uint8).reshape(extent[1],extent[0],4)[::-1].copy()
            sky=np.linspace([110,153,191],[185,204,213],extent[1])[:,None,:].astype('u1')
            image[:,:,:3]=np.where(image[:,:,3:4]==0,sky,image[:,:,:3])
            rgb=np.asarray(Image.fromarray(image[:,:,:3]).resize((width,height),Image.Resampling.BOX))
            guide=np.frombuffer(guides.read(),'<f4').reshape(extent[1],extent[0],4)[::-1][1::scale,1::scale];ids=guide[:,:,3]; open_sky=ids==0
            motion=guide[:,:,1:3].copy()/scale
            if open_sky.any():
                rays=np.stack(((xx[open_sky]+.5)*2/width-1,1-(yy[open_sky]+.5)*2/height,np.ones(open_sky.sum())),axis=-1)@np.linalg.inv(cur[[0,1,3],:3]).T
                clip=rays@prev[[0,1,3],:3].T;ndc=clip[:,:2]/clip[:,2:3]
                motion[open_sky]=np.column_stack(((ndc[:,0]+1)*width/2-.5-xx[open_sky],(1-ndc[:,1])*height/2-.5-yy[open_sky]))
            if frame==0: motion.fill(0)
            assert np.isfinite(motion).all() and np.all((guide[:,:,0]>=0)&(guide[:,:,0]<=1.00001))
            coverage.append(float(np.mean(ids>=GRASS))); actor.append(float(np.mean(ids==2)))
            if last_ids is not None:
                px=np.rint(xx+motion[:,:,0]).astype(int);py=np.rint(yy+motion[:,:,1]).astype(int)
                valid=(px>=0)&(px<width)&(py>=0)&(py<height)&(ids==3)
                revealed+=int((last_ids[py[valid],px[valid]]>=GRASS).sum())
            last_ids=ids.copy()
            if labels is not None:
                ids.astype('<u4').tofile(labels)
            rgba=np.ones((height,width,4),'<f2');rgba[:,:,:3]=rgb.astype('f4')/255
            rgba.tofile(stream);guide[:,:,0].astype('<f4').tofile(stream);motion.astype('<f2').tofile(stream)
            if frame in {0,frames//4,frames//2,3*frames//4}:Image.fromarray(rgb).save(folder/f'source-{frame:03}.png')
    assert min(coverage)>.25 and min(actor)>.005 and revealed>0
    if surface_ids:
        np.save(folder/'blade-roots.npy', roots.astype('<f4'))
    data=dict(width=width,height=height,frames=frames,fps=30,path=path,frozen_wind=frozen_wind,
              actor_positions=actor_positions,view_projection=matrices,blades=len(roots),
              grass_coverage_mean=float(np.mean(coverage)),grass_coverage_min=min(coverage),actor_coverage_min=min(actor),
              revealed_stone_pixels=revealed,provider=ctx.info['GL_RENDERER'])
    if path=='orbit': data.update(orbit_degrees=360,orbit_radius=3.65)
    else: data.update(forward_units_per_second=1.8)
    if path=='forward-turn':
        data.update(turn_start_degrees=TURN_START_DEGREES,turn_degrees_per_second=TURN_DEGREES_PER_SECOND,orbit_radius=3.65,
                    camera_yaw_radians=[float(forward_turn_yaw(frame)) for frame in range(frames)])
    (folder/'scene.json').write_text(json.dumps(data,indent=2)+'\n');print({key:value for key,value in data.items() if key!='view_projection'})


if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__);parser.add_argument('out',type=Path)
    parser.add_argument('--width',type=int,default=640);parser.add_argument('--height',type=int,default=360);parser.add_argument('--frames',type=int,default=150)
    parser.add_argument('--surface-ids',action='store_true',help='also export the visible surface ID at each guide sample')
    parser.add_argument('--path',choices=('orbit','forward','forward-turn'),default='orbit')
    parser.add_argument('--frozen-wind',action='store_true')
    options=parser.parse_args()
    if min(options.width,options.height)<1 or options.frames<4:parser.error('positive dimensions and at least four frames required')
    render(options.out,options.width,options.height,options.frames,options.surface_ids,options.path,options.frozen_wind)
