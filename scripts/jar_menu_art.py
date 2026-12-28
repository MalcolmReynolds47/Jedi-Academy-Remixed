# SPDX-License-Identifier: GPL-2.0-only
"""Original MP menu geometry. No reference images or installed artwork as input."""
from io import BytesIO
from math import cos, hypot, pi, sin
from random import Random

from PIL import Image, ImageDraw


def png(image):
    data = BytesIO()
    image.save(data, "PNG", compress_level=8)
    return data.getvalue()


def plates():
    """Four states across, eight silhouettes down. The central third stretches."""
    # Authored in an 80 by 40 space. Keep the seams at x=24 and 56 flat.
    shapes = (
        [(1,8),(8,1),(68,1),(79,12),(79,30),(70,39),(7,39),(1,33)],
        [(1,14),(5,6),(15,1),(64,1),(69,6),(74,6),(79,15),(79,25),
         (74,34),(69,34),(64,39),(15,39),(5,34),(1,26)],
        [(1,19),(15,3),(73,3),(79,9),(79,31),(73,37),(15,37),(1,21)],
        [(1,3),(66,3),(71,8),(79,8),(79,32),(71,32),(66,37),(1,37)],
        [(1,3),(79,3),(79,31),(73,37),(7,37),(1,31)],
        [(1,38),(1,11),(11,1),(69,1),(79,11),(79,38)],
        [(1,2),(73,2),(79,8),(79,32),(73,38),(1,38)],
        [(1,9),(9,1),(71,1),(79,9),(79,31),(71,39),(9,39),(1,31)]
    )
    # Top, bottom, edge, light. Value and shape both carry the state.
    blue = ("#294269","#10203a","#7797bb","#99d9ff")
    brass = ("#635036","#302438","#dfb168","#ffdf93")
    steel = ("#202d4a","#10192e","#61789f","#9dbbdf")
    standard = (blue,brass,steel,("#233956","#13233c","#7195b0","#a9d4ed"),
                ("#070e20","#101e32","#7293b2","#96deed"),steel,steel,
                ("#492736","#271927","#bd7f75","#ffb395"))
    focus = ("#206994","#12426b","#f4e1a1","#fff7bf")
    active = ("#165368","#0c334c","#54e7f3","#a8ffff")
    dim = ("#222a3b","#171f2e","#46536b","#8895a7")
    atlas = Image.new("RGBA",(1024,1024))
    unit = 8
    w, h = 80*unit, 40*unit

    def points(rows):
        return [(round(x*unit),round(y*unit)) for x,y in rows]

    for row,shape in enumerate(shapes):
        for column,palette in enumerate((standard[row],focus,active,dim)):
            top,base,edge,light = palette
            tile = Image.new("RGBA",(w,h))
            draw = ImageDraw.Draw(tile)
            a,b = (bytes.fromhex(c[1:]) for c in (top,base))
            for i in range(h):
                t = i/(h-1)
                f = .87*t + .13*(t>.47)
                draw.line((0,i,w,i), tuple(round(x+(y-x)*f) for x,y in zip(a,b)))
            contour = points(shape+[shape[0]])
            draw.line(contour, "#030916", width=unit*5, joint="curve")
            draw.line(contour, edge, width=unit*3, joint="curve")
            mask = Image.new("L",(w,h))
            ImageDraw.Draw(mask).polygon(contour,fill=255)
            tile.putalpha(mask)

            def line(coords, shade, width=1):
                draw.line(points(coords), shade, width=round(width*unit), joint="curve")

            if column == 3:
                line([(66,17),(73,17)],light,1.6)
                line([(66,23),(73,23)],light,1.6)
            elif row == 1:
                line([(15,5),(9,8),(5,15),(5,25),(9,32),(15,35)],light,1.25)
                line([(68,14),(73,20),(68,26)],light,1.7)
                line([(65,15),(69,20),(65,25)],edge,.8)
                line([(19,3.5),(61,3.5)],light,.65)
            elif row == 0:
                line([(4,14),(4,9),(9,4),(18,4)],light,1.2)
                line([(61,36),(69,36),(76,29)],edge,.9)
                line([(72,16),(75,20),(72,24)],light,1.35)
            elif row == 2:
                line([(12,14),(7,20),(12,26)],light,1.6)
                line([(18,6),(69,6)],edge,.6)
            elif row == 3:
                line([(4,11),(4,29)],light,1.6)
                line([(72,14),(75,20),(72,26)],light,1.35)
            elif row == 4:
                line([(4,10),(4,29),(9,34),(71,34),(76,29),(76,10)],light,1)
                line([(5,6),(75,6)],"#020610",1.6)
            elif row == 5:
                line([(4,35),(76,35)],light,2.8 if column == 2 else .9)
            elif row == 6:
                line([(4,6),(4,34)],light,2.2)
            else:
                for x in (7,11,15):
                    line([(x,23),(x+3,17)],light,1.6)
            atlas.paste(tile.resize((256,128),Image.Resampling.LANCZOS),(256*column,128*row))
    return atlas


def symbols():
    """Monochrome marks tinted by the menu. Each cell has a clear gutter."""
    sheet = Image.new("RGBA",(1024,1024))
    for index in range(16):
        tile = Image.new("RGBA",(256,256))
        d = ImageDraw.Draw(tile)
        ink = "white"

        def line(*points, weight=2):
            d.line([(round(x*8),round(y*8)) for x,y in points],ink,width=round(weight*8),joint="curve")

        def ring(x,y,r,fill=False):
            d.ellipse(((x-r)*8,(y-r)*8,(x+r)*8,(y+r)*8),ink if fill else None,ink,13)

        if index == 0:  # Navigation
            ring(16,16,10)
            d.polygon([(128,13),(158,141),(232,199),(128,163),(24,199),(98,141)],ink)
            line((16,23),(16,30))
        elif index == 1:  # Build
            line((3,9),(16,3),(29,9),(29,23),(16,29),(3,23),(3,9),(16,15),(29,9))
            line((16,15),(16,29))
            line((9,6),(22,12))
        elif index in (2,4):  # Party and profile
            if index == 2:
                for x in (6,26):
                    ring(x,13,3)
                    line((x-4,24),(x-4,21),(x-2,19),(x+2,19),(x+4,21),(x+4,24))
            ring(16,10,5)
            line((8,27),(8,23),(12,19),(20,19),(24,23),(24,27),(8,27))
        elif index == 3:  # Connect
            for x,y in ((6,16),(25,6),(25,26)):
                ring(x,y,4)
            line((10,14),(21,8))
            line((10,18),(21,24))
        elif index == 5:  # Tuning
            for y,x in ((7,12),(16,21),(25,10)):
                line((3,y),(x-3,y))
                ring(x,y,3)
                line((x+3,y),(29,y))
        elif index == 6:  # Input
            line((12,4),(20,4),(20,12),(28,12),(28,20),(20,20),(20,28),
                 (12,28),(12,20),(4,20),(4,12),(12,12),(12,4))
            ring(16,16,2,True)
        elif index == 7:  # Screen
            line((3,5),(29,5),(29,23),(3,23),(3,5))
            line((16,23),(16,27))
            line((10,27),(22,27))
            line((7,15),(13,9),weight=1.5)
        elif index == 8:  # Shuffle
            line((3,7),(9,7),(22,25),(29,25))
            line((3,25),(9,25),(14,18))
            line((18,13),(22,7),(29,7))
            for y in (7,25):
                line((24,y-5),(29,y),(24,y+5))
        elif index == 9:
            line((10,6),(25,16),(10,26),(10,6),weight=3)
        elif index == 10:
            line((7,13),(25,13),(25,27),(7,27),(7,13))
            line((11,13),(11,8),(14,5),(18,5),(21,8),(21,13))
            ring(16,20,2,True)
        elif index == 11:
            line((4,16),(12,24),(28,7),weight=3)
        elif index == 12:
            ring(16,16,12)
            ring(16,16,5)
            for x,y in ((0,1),(0,-1),(1,0),(-1,0)):
                line((16+x*9,16+y*9),(16+x*14,16+y*14))
        elif index == 13:
            line((6,3),(23,3),(27,7),(27,29),(6,29),(6,3))
            for y in (10,16,22):
                line((11,y),(22,y))
        elif index == 14:
            line((7,27),(14,7),(25,27),(7,27))
            line((4,6),(28,6))
        else:
            line((9,6),(9,26),weight=4)
            line((23,6),(23,26),weight=4)
        sheet.paste(tile,(index%4*256,index//4*256))
    return sheet.resize((512,512),Image.Resampling.LANCZOS)


def chart():
    """A quiet star chart, with the brightest light outside the reading area."""
    size = 1024
    bg = Image.new("RGB",(size,size))
    data = bg.load()
    for y in range(size):
        v = y/size
        for x in range(size):
            u = x/size
            r = hypot((u-.85)*4/3,v-.41)
            limb = max(0, 1-abs(r-.457)*7)**3
            haze = max(0,1-abs(v+.33*u-.44)*1.5)**3
            glow = limb*(1-v)**2
            data[x,y] = (int(7+10*haze+13*glow), int(12+12*haze+58*glow), int(26+28*haze+80*glow))
    d = ImageDraw.Draw(bg,"RGBA")
    rng = Random(461)
    for _ in range(950):
        x,y=rng.randrange(size),rng.randrange(size)
        strength=rng.randrange(28,155)
        d.point((x,y),(168,209,246,strength))
        if strength>147:
            d.ellipse((x-1,y-1,x+1,y+1),(203,235,255,110))
    for r in (330,385,430,467,474,581,634):
        d.ellipse((870-r*.75,420-r,870+r*.75,420+r),outline=(146,188,236,42 if r==467 else 19))
    for i in range(240):
        a=i*pi/120
        end=489 if not i%10 else 482
        d.line([(870+cos(a)*r*.75,420+sin(a)*r) for r in (476,end)],(159,198,242,52))
    for x,y,r in ((593,123,4),(821,37,3),(289,403,3),(464,193,5),(923,747,3)):
        d.ellipse((x-r,y-r,x+r,y+r),outline=(142,204,241,110))
        d.point((x,y),(224,243,255,190))
    return bg


def menu_art():
    return {f"jar/menu/{name}.png": png(draw()) for name,draw in
            (("plates",plates),("symbols",symbols),("chart",chart))}
