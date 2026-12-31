"""Dựng mẫu số học độc lập. Chạy bằng Python với NumPy và Pillow."""
from pathlib import Path
import numpy as np
from PIL import Image, ImageFilter

OUT = Path(__file__).resolve().parents[8] / 'build' / 'kinh'
OUT.mkdir(exist_ok=True, parents=True)
D = 3.5
H, W = 1260, 2800


def image(a):
    return Image.fromarray(np.clip(a * 255 + .5, 0, 255).astype('uint8'))


def array(im):
    return np.asarray(im, dtype='float32') / 255


def smooth(a, b, x):
    u = np.clip((x-a)/(b-a), 0, 1)
    return u*u*(3-2*u)


def wallpaper():
    y, x = np.ogrid[:H, :W]
    x, y = x.astype('f')/D, y.astype('f')/D
    t = .5 + .5*np.sin(x/115 + y/98)
    rgb = np.stack([.24+.62*t, .2+.32*t, .68+.12*t], -1)
    for i in range(3):
        delta = y - 80 - 90*i - 52*np.cos(.011*x + i*2.1)
        band = np.array([[.35,.56,.98], [.23,.91,.87], [.12,.68,.6]], 'f')[i]
        color = band * (.27+.73*np.exp(-np.maximum(0,delta)/78))[..., None]
        rgb = np.where((delta>0)[...,None], color, rgb)
    # Lưới chéo và dải màu hẹp để thấy chỗ ảnh đổi chiều.
    line = ((x + .68*y) % 52 < 3) | ((x - .52*y) % 90 < 2)
    rgb += (1-rgb)*line[...,None]*.56
    for i in range(5):
        mark = np.abs(x - 100 - 146*i + 44*np.cos(y/56+i)) < 8
        rgb = np.where(mark[...,None], [.99,.61,.32], rgb).astype('f')
    return rgb


def sample(a, x, y):
    x = np.clip(x, 0, a.shape[1]-1.001)
    y = np.clip(y, 0, a.shape[0]-1.001)
    i, j = x.astype('i'), y.astype('i')
    fx, fy = (x-i)[...,None], (y-j)[...,None]
    return ((a[j,i]*(1-fx)+a[j,i+1]*fx)*(1-fy)
            + (a[j+1,i]*(1-fx)+a[j+1,i+1]*fx)*fy).astype('f')


def pane(dst, src, box, radius, blur, gain, rim, bend, solid, shadow, dark, *, sidebar=False, panel=False):
    x0,y0,w,h = box
    scale = .5 if blur <= 10 else .25
    density = scale*D
    tint = np.array([37,38,43] if dark else [244,245,248], 'f')/255
    base = image(src).resize((round(W*scale),round(H*scale)), Image.Resampling.BILINEAR)
    bg = array(base)
    gray = (bg @ np.array([.213,.715,.072],'f'))[...,None]
    bg = array(image(gray+(bg-gray)*gain).filter(ImageFilter.GaussianBlur(.57735*blur*density+.5)))
    opacity = .62*(1+solid*(1-.62**3))
    if sidebar:
        tint = np.array([38,39,43] if dark else [233,234,237], 'f')/255
        opacity = (208 + int(47*.62**2))/255
    elif not shadow or h>60:
        probes = bg[round(y0*density):round((y0+h)*density):10,
                    round(x0*density):round((x0+w)*density):10]
        def luma(c):
            return np.mean(np.where(c<.04045, c/12.92, ((c+.055)/1.055)**2.4)
                           @ [.2126,.7152,.072])+.05
        fg = luma(np.array([242,242,244] if dark else [29,29,31])/255)
        while opacity<1:
            ratio = luma(probes*(1-opacity)+opacity*tint)/fg
            if max(ratio,1/ratio)>=4.5:
                break
            opacity += 1/255
    bg = bg*(1-opacity)+opacity*tint
    y,x = np.mgrid[:round(h*density), :round(w*density)].astype('f')
    x,y = (x+.5)/density-w/2, (y+.5)/density-h/2
    qx, qy = abs(x)-w/2, abs(y)-h/2
    ax, ay = np.maximum(qx+radius,0), np.maximum(qy+radius,0)
    length = np.hypot(ax,ay)
    d = np.maximum(radius,-np.maximum(qx,qy))-length
    assert abs(d[0,d.shape[1]//2]-.5/density)<.001
    assert abs(d[d.shape[0]//2,0]-.5/density)<.001
    nx = np.sign(x)*np.where(length>.001,ax/np.maximum(.001,length),qx>qy)
    ny = np.sign(y)*np.where(length>.001,ay/np.maximum(.001,length),qx<=qy)
    u = np.clip(1-d/max(.001,rim),0,1)
    shift = min(bend,1.65*min(w,h)/2)*(1-np.sqrt(1-u*u))
    if rim:
        # Mẫu đầu tiên đi xa hơn mẫu thứ hai, giữa tấm không bị dịch.
        assert shift[0,shift.shape[1]//2] > shift[1,shift.shape[1]//2]+1/density
        assert shift[shift.shape[0]//2,shift.shape[1]//2] == 0
        assert np.allclose((nx*nx+ny*ny)[(d>=0)&(d<rim)],1,atol=.001)
    sx = (x+x0+w/2-nx*shift)*density-.5
    sy = (y+y0+h/2-ny*shift)*density-.5
    color = sample(bg,sx,sy)
    if rim:
        fringe = density*.85*smooth(.65,1,u)
        for i,k in [(0,1),(2,-1)]:
            color[...,i] = sample(bg,sx+k*nx*fringe,sy+k*ny*fringe)[...,i]
        facing = -.6*nx-.8*ny
        along = -.96*x/w-1.04*y/h
        lamp = smooth(.08,.95,facing)*(.62+.38*along)
        bounce = smooth(.08,.95,-facing)*(.62-.38*along)
        line,halo = 1-smooth(.32,1.18,d), 1-smooth(0,8,d)
        shine = (lamp+.58*bounce)*line+(.07+.19*lamp)*halo
        shade = np.maximum(ny,0)*halo*(1-line)*.19
        color *= (1-shade[...,None])
        color += (1-color)*np.minimum(1,shine[...,None])
    left, top = round(x0*D), round(y0*D)
    size = round(w*D), round(h*D)
    mask = Image.new('L',(W,H))
    from PIL import ImageDraw
    draw = ImageDraw.Draw(mask)
    if panel:
        a = min(radius*1.4*D, min(size)/2)
        b = a*(.52/1.4)
        t = np.linspace(0, 1, 64)
        arc = a*(1-t)**3 + 3*b*t*(1-t)**2
        dx, dy = size[0]-1, size[1]-1
        corner = list(zip(arc, arc[::-1]))
        points = corner + [(y,dy-x) for x,y in corner] + [(dx-x,dy-y) for x,y in corner] + [(dx-y,x) for x,y in corner]
        draw.polygon([(left+x,top+y) for x,y in points], fill=255)
        for u,v in [(0,0),(dx,0),(0,dy),(dx,dy)]:
            assert mask.getpixel((left+u,top+v)) == 0
        assert mask.getpixel((left+dx//2,top)) == 255
    else:
        draw.rounded_rectangle((left,top,left+size[0]-1,top+size[1]-1), radius*D, fill=255)
    if shadow:
        shade = Image.new('L',(W,H))
        shade.paste(mask,(0,round(.32*shadow*D)))
        shade = shade.filter(ImageFilter.GaussianBlur(.57735*shadow*D+.5))
        dst.paste((0,0,0),(0,0,W,H),shade.point(lambda c:c*(.4 if dark else .2)))
    dst.paste(image(color).resize(size,Image.Resampling.BILINEAR),(left,top),mask.crop((left,top,left+size[0],top+size[1])))


if __name__ == '__main__':
    src = wallpaper()
    image(src).save(OUT/'pattern.png')
    for dark in [True,False]:
        dst = image(src)
        pane(dst,src,(24,44,150,192),0,32,.78,0,0,0,0,dark,sidebar=True)
        pane(dst,src,(208,52,290,176),20,8,1.6,20,34,-.8,22,dark,panel=True)
        pane(dst,src,(532,70,236,144),12,9,1.55,16,28,-.68,22,dark)
        pane(dst,src,(104,276,592,58),22,3.5,1.72,22,38,-1,16,dark)
        name = 'dark' if dark else 'light'
        dst.save(OUT/(name+'.png'))
        dst.resize((1280,576),Image.Resampling.LANCZOS).save(OUT/(name+'-small.png'))
        print(OUT/name)
