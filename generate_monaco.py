"""Street course, Port Hercule and Monte Carlo scenery. Run generate_circuit.py monaco."""
import json
import math
import random

import numpy as np
from PIL import Image, ImageDraw, ImageFont

from generate_f1_scene import ROOT

X, Y, Z = np.eye(3)


def route(length):
    geo = np.array(json.loads((ROOT / "tracks/monaco_lonlat.json").read_text())[:-1])
    east, north = ((geo - [7.422, 43.735]) * [80340, 111195]).T
    # The simulation's shared garages and pit autopilot use a straight along +X.
    east[114:125] = -60
    east[111:114] = [-10, -31, -46]
    east[125:128] = [-55, -50, -46]
    north[118] = 0
    # Approximate heights relative to the quay, anchored at the named corners.
    heights = np.interp(np.arange(len(geo)),
        [0, 7, 12, 21, 29, 38, 40, 48, 53, 128, 132, 140, 148, 153, 158],
        [40, 32, 24, 19, 13, 6, 5, 4, 0, 0, 3, 21, 39, 42, 40])
    source = np.roll(np.column_stack((north, heights, east + 60)), -118, axis=0)
    controls, landmarks = [], {}
    for i, (p, q) in enumerate(zip(source, np.roll(source, -1, axis=0))):
        landmarks[(i + 118) % len(source)] = len(controls)
        controls.extend(np.linspace(p, q, math.ceil(np.linalg.norm(q-p)/10), endpoint=False))
    controls = np.array(controls)
    # Match Track.cpp's closed Catmull-Rom and eight samples per control point.
    a,b,c,d = [np.roll(controls, k, axis=0)[:,None,:] for k in (1,0,-1,-2)]
    t = np.arange(8)[None,:,None] / 8
    path = (.5*(2*b + (c-a)*t + (2*a-5*b+4*c-d)*t*t + (3*b-a-3*c+d)*t**3)).reshape(-1,3)
    arc = np.r_[0, np.cumsum(np.linalg.norm(np.roll(path,-1,axis=0)-path, axis=1))]
    scale = length / arc[-1]
    samples = np.linspace(0,length,1670,endpoint=False)
    points = np.column_stack([np.interp(samples, arc*scale, np.r_[col,col[0]]*scale) for col in path.T])
    at = {k:round(arc[v*8]*len(points)/arc[-1]) for k,v in landmarks.items()}
    return controls*scale + 40*Z, points + 40*Z, at


COLORS = dict(white='#fff9ea', red='#dc2132', steel='#9ca6af', iron='#414654',
              concrete='#b4aea2', roof='#bd6246', cream='#f2dab9', gold='#deac54',
              glass='#22425a', sea='#136982', deep='#10536f', pool='#31dce4',
              pine='#355448', leaf='#56805a', rock='#78786f', sand='#c99379',
              navy='#122743', teal='#018781', orange='#ff6912', black='#242833')


def texture(out):
    atlas = Image.new('RGB', (2048, 2048))
    tiles = {}

    def add(key, tile):
        i = len(tiles)
        x, y = i%8*256, i//8*256
        atlas.paste(tile, (x,y))
        tiles[key] = [(u/2048,1-v/2048) for u,v in
                      [(x+5,y+251),(x+251,y+251),(x+251,y+5),(x+5,y+5)]]

    for key, color in COLORS.items():
        add(key,Image.new('RGB',(256,256),color))
    for k,color in enumerate(['#edc0a3','#e9d8bd','#ffedcf','#daa179','#dcd9d6','#f3d09b']):
        tile = Image.new('RGB',(256,256),color)
        draw = ImageDraw.Draw(tile)
        for y in range(6,250,31):
            for x in range(10,250,30):
                draw.rectangle((x,y,x+22,y+23),'#fff4de')
                draw.rectangle((x+2,y+2,x+20,y+22),random.choice(
                    ['#345161','#497180','#253844','#93a8ac','#eed597']))
                draw.line((x+11,y,x+11,y+23),'#e9dfd4',2)
            draw.rectangle((4,y+19,252,y+23),'#566272')
            draw.rectangle((4,y+24,252,y+27),'#fff3df')
            draw.rectangle((4,y+28,252,y+30),'#997c72')
        add('facade'+str(k),tile)
    for name,color in [('MONACO','red'), ('MONTE CARLO','navy'), ('PORT HERCULE','teal'),
                       ('CASINO','navy'), ('GRAND PRIX','red')]:
        tile = Image.new('RGB',(256,256),COLORS[color])
        draw = ImageDraw.Draw(tile)
        font = ImageFont.truetype('DejaVuSans-Bold.ttf',int(330/len(name)))
        draw.text((128,128),name,font=font,anchor='mm',fill='white')
        add(name,tile.resize((256,256*4)).crop((0,384,256,640)))
    tile = Image.new('RGB',(256,256),'#283746')
    draw = ImageDraw.Draw(tile)
    for y in range(0,256,32):
        for x in range(0,256,16):
            draw.rounded_rectangle((x,y+11,x+14,y+31),4,random.choice(list(COLORS.values())))
            draw.ellipse((x+2,y,x+12,y+13),random.choice(['#deb193','#a86945','#e8be9f']))
            draw.rectangle((x+1,y,x+13,y+4),random.choice(['red','white','black']))
    add('fans',tile)
    # The scene shader reserves the upper-right UV corner for emission.
    atlas.paste('white', (1792,0,2048,256))
    tiles['lamp'] = [(.94,.94)]*4
    atlas.save(out/'riviera.png')
    Image.new('RGB',(8,8),'#282828').save(out/'matte.png')
    return tiles


class Mesh:
    def __init__(self,out,name,tiles):
        self.tiles = tiles
        self.file = (out/(name+'.obj')).open('w')
        self.file.write(f'mtllib {name}.mtl\no {name}\nusemtl surface\n')
        maps = ('../../f1_circuit/asphalt.png','../../f1_circuit/asphalt_specular.png') if name=='track' else ('riviera.png','matte.png')
        (out/(name+'.mtl')).write_text(f'newmtl surface\nKd 1 1 1\nmap_Kd {maps[0]}\nmap_Ks {maps[1]}\n')
        self.uv = {}
        self.normals = {}
        self.count = 0

    def quad(self,points,color,normal):
        uv = self.tiles[color] if isinstance(color,str) else color
        a,b,c,d = points
        n = np.cross(b-a,d-a)
        if n @ normal < 0:
            points = [b,a,d,c]
            n = -n
        magnitude = np.linalg.norm(n)
        if magnitude < 1e-7:
            return
        key = '%.4f %.4f %.4f'%tuple(n/magnitude)
        if key not in self.normals:
            self.normals[key] = len(self.normals)+1
            self.file.write('vn '+key+'\n')
        face = []
        for point,coord in zip(points,uv):
            if coord not in self.uv:
                self.uv[coord] = len(self.uv)+1
                self.file.write('vt %.5f %.5f\n'%coord)
            self.count += 1
            self.file.write('v %.3f %.3f %.3f\n'%tuple(point))
            face.append(f'{self.count}/{self.uv[coord]}/{self.normals[key]}')
        self.file.write('f '+' '.join(face)+'\n')

    def box(self,p,width,height,depth,color,axis=X,top=None):
        # p is the centre of the base. Width follows axis.
        along = axis*width/2
        across = np.cross(axis,Y)*depth/2
        up = height*Y
        for u,v in [(along,across),(across,-along),(-along,-across),(-across,along)]:
            a,b = p+v-u,p+v+u
            self.quad([a,b,b+up,a+up],color,v)
        self.quad([p+up+u+v for u,v in [(-along,-across),(along,-across),
                  (along,across),(-along,across)]],top or color,Y)


def generate(circuit):
    random.seed(1929)
    out = ROOT / circuit['scene']
    out.mkdir(exist_ok=True,parents=True)
    controls, path, at = route(circuit['length'])
    tiles = texture(out)
    road, city, lights = [Mesh(out,key,tiles) for key in circuit['localScenery']]
    tangent = np.roll(path,-1,axis=0)-np.roll(path,1,axis=0)
    tangent[:,1] = 0
    tangent /= np.linalg.norm(tangent,axis=1)[:,None]
    right = np.cross(tangent,Y)
    boxes = []
    for i,p in enumerate(path):
        j = (i+1)%len(path)
        q = path[j]
        r,s = right[i],right[j]

        def strip(left,low,outer,high,paint,normal=Y,mesh=city):
            mesh.quad([p+r*left+Y*low,q+s*left+Y*low,q+s*outer+Y*high,
                       p+r*outer+Y*high],paint,normal)

        u,v = i/3,(i+1)/3
        strip(-6.3,0,6.3,0,[(u,0),(v,0),(v,1),(u,1)],Y,road)
        tunnel = at[40] <= i < at[48]
        for side in (-1,1):
            wall = 6.15*side
            inward = -side*r
            pit = side==1 and abs(p[0])<146 and abs(p[2]-40)<2
            strip(side*5.1,.022,side*5.24,.022,'white')
            if pit:
                strip(5.3,-.025,20,-.025,'concrete')
                if abs(p[0])>76:
                    continue
            else:
                strip(side*5.28,.025,wall,.045,'red' if i%2 else 'white')
                strip(wall,-4-p[1],wall,.05,'rock',-inward)
            a,b = p+wall*r,q+wall*s
            # Bound diagonal walls with short boxes even on the outside of tight bends.
            steps = max(1,math.ceil(min(abs(b[0]-a[0]),abs(b[2]-a[2]))/.55))
            prev = a
            for k in range(1,steps+1):
                end = a + (b-a)*(k/steps)
                boxes.append(dict(min=(np.minimum(prev,end)-[.08,.2,.08]).round(3).tolist(),
                                  max=(np.maximum(prev,end)+[.08,1.15,.08]).round(3).tolist()))
                prev = end
            paint = 'steel' if i%60<45 else ('red' if i%4<2 else 'white')
            strip(wall,0,wall,1.04,paint,inward)
            strip(wall,1.04,wall+.28*side,1.04,'white')
            strip(wall+.28*side,0,wall+.28*side,1.04,'iron',-inward)
            if paint=='steel':
                for h in (.33,.68):
                    strip(wall-.015*side,h,wall-.015*side,h+.048,'iron',inward)
            if not tunnel and not pit:
                if i%3==0:
                    city.box(a+Y, .105,2.4,.11,'iron',tangent[i])
                for h in (2.12,3.28):
                    strip(wall,h,wall,h+.04,'iron',inward)
        if tunnel:
            strip(-7,5.65,7,5.65,'iron',-Y)
            strip(-7,6.25,7,6.25,'concrete')
            strip(6.6,0,6.6,5.7,'cream',-r)
            strip(6.57,1.6,6.57,1.95,'red',-r)
            if i%5==0 or i<at[41] or i>at[46]:
                strip(-6.6,0,-6.6,5.7,'concrete',r)
            if i%3!=0:
                for offset in (-3.7,3.7):
                    strip(offset,5.58,offset+.38,5.58,'lamp',-Y,lights)
            if i%6==0:
                city.box(p+5.33*Y, .35,.34,13.4,'steel',tangent[i])
        if i in (at[40],at[48]):
            city.box(p+5.65*Y,1,2.15,15,'concrete',tangent[i])
            city.box(p+5.85*Y,12,1.65,1.1,'MONACO',r)
        if i in (at[128],at[7],at[53],at[65],at[99]):
            for side in (-1,1):
                city.box(p+6.65*side*r,.55,5.5,.55,'steel')
            city.box(p+5.3*Y,14,1.9,.8,'GRAND PRIX',r)

    # Keep both pit openings accessible and close the boundary behind the apron.
    def pit_edge(x):
        return X*x + Z*(46.15+14*min(1,(148-abs(x))/32))

    for x in range(-148,148,2):
        if -72 <= x < 72:
            continue
        a,b = pit_edge(x),pit_edge(x+2)
        city.quad([a,b,b+Y,a+Y],'steel',-Z)
        boxes.append(dict(min=(np.minimum(a,b)-.12).tolist(),
                          max=(np.maximum(a,b)+Y+.12).tolist()))
    for x in (-1,0):
        for k in range(24):
            city.box(X*x+Z*(34.25+.5*k)+.035*Y,.96,.01,.5,'white' if (k+x)%2 else 'black')
    for x in range(-8,-161,-8):
        for side in (-1,1):
            city.box(X*x+Z*(40+side*2.6)+.025*Y,.16,.01,2.5,'white')
    coords = json.loads((ROOT/'models/f1_circuit/scene_coords.json').read_text())
    coords.pop('venue_boxes',None)
    coords['waypoints_gl'] = controls.round(5).tolist()
    coords['light_heads_gl'] = [(path[at[k]]+15*Y).tolist() for k in (128,150,21,53,74,99)]
    coords['aabb'] = {k:coords['aabb'][k] for k in ('pit_building','start_bridge','start_bridge_pillars')}
    coords['aabb']['barrier_segments'] = boxes
    coords['track'].update(width=10.4,length=circuit['length'],tv_tunnel=[at[k]/len(path) for k in (40,48)],drs_zone_gl={
        k:path[int(f*len(path))].tolist() for k,f in zip(('detection','start','end'),circuit['drs'])})
    (out/'scene_coords.json').write_text(json.dumps(coords,separators=(',',':'))+'\n')
    scenery(city,path,at,tangent,right)
    for mesh in (road,city,lights):
        mesh.file.close()


def scenery(city,path,at,tangent,right):
    box = city.box
    # Water, harbour apron, the Rocher, and terraced inland slopes.
    box(-6*Y,3600,3.8,3600,'sea')
    for x,z,w,d in [(0,-130,2400,420),(-100,103,480,73),(-290,179,187,115),
                    (170,164,108,124),(284,262,200,70),(389,342,216,105),
                    (632,540,236,472),(900,420,460,780),(416,155,400,320)]:
        box(x*X+z*Z-4*Y,w,3.8,d,'concrete')
    def hillside(x,row):
        relief = .87+.2*math.cos(x/142)+.1*math.sin(x/64)+.045*math.cos(x/13+row)
        return X*x + Y*(2+8*row**1.5*relief) - Z*(30+58*row)

    for row in range(14):
        for x in range(-1300,1300,26):
            city.quad([hillside(x,row),hillside(x+26,row),hillside(x+26,row+1),
                       hillside(x,row+1)],'rock' if (x//26+row)%5==0 else 'pine',Y)
    box(-Y*4,2600,3.7,80,'concrete')
    for z in range(30,651,20):
        edge = 352+15*math.sin(z/31)+6*math.cos(z/11)
        box(-X*(670+edge)/2+z*Z-5*Y,670-edge,54+3*math.sin(z/26),21,
            'rock' if z%60 else 'pine',X,'leaf')

    # The side of the Fairmont facing the sea steps out above the tunnel.
    for i in range(at[40]+7,at[46],12):
        p = path[i]+right[i]*8
        box(p+6.5*Y,25,23,35,'facade4',tangent[i],'cream')
        for floor in range(8):
            box(p+(6.5+floor*3)*Y,25.4,.42,37,'white',tangent[i])
    for i in range(at[40]+3,at[48],5):
        box(path[i]+right[i]*8-Y*4,11,11,2,'concrete',tangent[i])

    # Stands face the course. Two blocks of seats are separated by an aisle.
    def stand(i,side,width,rows):
        along,back = tangent[i],right[i]*side
        front = path[i]+back*9
        for row in range(rows):
            base = front+back*row*1.14
            box(base-Y*2,width,3+row*.58,1.15,'steel',along,'red')
            for sign in (-1,1):
                box(base+along*sign*width*.25+Y*(1+row*.58),width*.5-1,.88,.53,'fans',along)
        box(front+back*(rows*1.14)+Y*rows*.58,width,1.4,.3,'red',along)
        for k in (-.38,0,.38):
            pole = front+back*rows*1.14+along*width*k
            box(pole,.09,rows*.58+5,.09,'iron')
            box(pole+Y*(rows*.58+3.7)+along*1.2,2.4,.65,.08,'white',along)
            box(pole+Y*(rows*.58+4.35)+along*1.2,2.4,.65,.08,'red',along)
    for i in (0,30,1640):
        stand(i,-1,56,14)
    for i,side,w,rows in [(113,-1,23,10),(478,-1,30,10),(1100,1,37,8),
                         (1209,-1,23,13),(1224,-1,31,16),(1243,-1,39,16),
                         (1257,-1,18,12),(1307,1,40,9),(1330,1,42,10),
                         (1398,1,34,11),(1485,1,28,8)]:
        stand(i,side,w,rows)

    # Rainier III pool, diving platform, marina fingers and moored yachts.
    box(-37*X+164*Z-4*Y,76,4.35,44,'cream')
    box(-37*X+164*Z+.36*Y,50,.12,25,'pool')
    for i in range(1,10):
        box(-37*X+(151.5+i*2.5)*Z+.49*Y,50,.04,.11,'white')
    box(-64*X+164*Z,2,9,3,'white')
    for h in (4,6,9):
        box(-62*X+164*Z+h*Y,6,.25,3,'white')
    for x,z,count in [(83,140,10),(25,166,10),(-126,151,9),(-179,181,9),(-234,220,10)]:
        box(x*X+Z*(z+count*7)-Y*3,3,2.4,count*14,'concrete')
        for k in range(count):
            for side in (-1,1):
                length = random.uniform(15,24)
                p = (x+side*(3+length*.5))*X+(z+7+k*14)*Z-2.4*Y
                box(p,length,2.9,7,'white' if k%4 else 'navy',X,'cream')
                for level in range(random.randint(2,4)):
                    size = length*(.78-.14*level)
                    base = p+Y*(2.9+level*1.85)
                    box(base,size,1.6,5.9,'glass')
                    box(base+1.6*Y,size+2,.28,6.8,'white')
                box(base+1.8*Y,.22,4,.22,'steel')
                box(base+4.8*Y,1.8,.4,.7,'white')
    for _ in range(1450):
        p = random.uniform(-350,310)*X+random.uniform(140,920)*Z
        box(p-2.21*Y,random.uniform(1,10),.03,.22,random.choice(['deep','teal','sea']))

    # Low-rise stucco blocks near the track, towers up the hillside.
    def building(p,w,h,d,axis=X):
        color = 'facade'+str(random.randrange(6))
        box(p-18*Y,w,h+18,d,color,axis,'cream')
        for floor in range(0,int(h),6):
            box(p+floor*Y,w+1.2,.36,d+1.2,'cream',axis)
        box(p+h*Y,w+1,.7,d+1,random.choice(['roof','white','sand']),axis)
        box(p+(h+.72)*Y,w*.55,2,d*.6,'concrete',axis)

    for row in range(8):
        for x in range(-540,1060,46):
            p = hillside(x+random.uniform(-5,5),row)-17*Z-8*Y
            building(p,random.randint(25,36),random.uniform(18,70),32)
    for z in range(40,351,26):
        building(-325*X+z*Z,22,random.uniform(12,26),22)
    for x in range(-620,-400,34):
        for z in range(62,602,38):
            building(x*X+z*Z+50*Y,31,random.uniform(9,24),31)
    for x in range(255,940,36):
        for z in range(25,765,36):
            p = x*X+z*Z
            if z > 285 and x < 280+(z-285)*.7:
                continue
            if np.min(np.linalg.norm((path-p)[:,[0,2]],axis=1))<34:
                continue
            if np.linalg.norm((p- [480,0,500]))<92:
                continue
            building(p,random.uniform(23,32),random.uniform(30,83),26)
    for i in range(0,len(path),16):
        for side in (-1,1):
            if at[40] <= i < at[48] or (at[48] <= i <= at[99] and side==-1):
                continue
            if i<100 or 1190<i<1410 or i>1560 or 373<i<470:
                continue
            p = path[i]+right[i]*side*26
            if np.min(np.linalg.norm((path-p)[:,[0,2]],axis=1))<25:
                continue
            building(p-Y*p[1],24,p[1]+random.uniform(15,40),25,tangent[i])

    # Casino terrace, twin cupolas, central pediment and red-and-white awnings.
    palace = 480*X+451*Z
    box(palace-3*Y,120,42,110,'sand',X,'leaf')
    box(palace,86,60,39,'facade2',X,'roof')
    for side in (-1,1):
        p = palace+side*32*X+16*Z
        box(p,17,66,19,'cream')
        for n in range(7):
            box(p+(66+n*1.35)*Y,17-1.6*n,1.4,19-1.6*n,'teal')
        box(p+75*Y,.8,6,.8,'gold')
    for x in range(-21,22,6):
        box(palace+x*X+21*Z+39*Y,1.6,17,2,'cream')
        box(palace+x*X+22*Z+44*Y,5,1,4,'red')
    box(palace+56*Y+21*Z,45,2,4,'cream')
    box(palace+59*Y+20*Z,23,4,3,'CASINO')
    # Low advertising panels facing the drivers along the harbour and the climb.
    for i in range(115,1550,13):
        if at[40]-5 < i < at[48]+5:
            continue
        if tangent[i-3] @ tangent[i+3] < .997:
            continue
        side = 1 if i%2 else -1
        panel = path[i]+right[i]*side*6.45
        box(panel+1.05*Y,9,1.15,.12,('MONACO','MONTE CARLO','PORT HERCULE')[i%3],tangent[i])
    for i in range(0,len(path),8):
        if at[40] <= i < at[48] or i<95 or i>1570:
            continue
        p = path[i]+right[i]*random.choice([-1,1])*10
        if np.min(np.linalg.norm((path-p)[:,[0,2]],axis=1))<9:
            continue
        height = random.uniform(6,11)
        box(p-Y*3,.45,height+3,.45,'sand')
        for k in range(11):
            axis = X*math.cos(k*2.4)+Z*math.sin(k*2.4)
            crown = p+height*Y
            bend = crown+axis*1.8+Y*(.3+k%3*.55)
            tip = crown+axis*(3.3+k%4*.32)-Y*(k%3*.73)
            edge = np.cross(axis,Y)*.55
            for normal,color in [(Y,'leaf'),(-Y,'pine')]:
                city.quad([crown-edge*.1,bend-edge,bend+edge,crown+edge*.1],color,normal)
                city.quad([bend-edge,tip-edge*.08,tip+edge*.08,bend+edge],color,normal)
