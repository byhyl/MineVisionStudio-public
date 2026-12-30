"""Encode a deterministic test DEM as an 8-bit grayscale PNG."""
from pathlib import Path
import numpy as np
from PIL import Image
y,x=np.mgrid[-1:1:900j,-1.1:1.1:1200j]
t=np.hypot(x,y)*12+.36*np.sin(6*x+2*y)+.25*np.sin(9*y-5*x)+.13*np.sin(x*17+y*11)
z=np.maximum(1.45,np.floor(t)+np.clip((t%1-.33)*1.65,0,1))
a=np.arctan2(y,x)
z=np.where(np.abs((t-a/(2*np.pi)+1.5)%3-1.5)<.105,t+.32,z)
z+=.09*np.sin(40*x+7*np.sin(y*16))+.05*np.sin(100*y+54*x)
folder=Path("resources/samples")
folder.mkdir(parents=True,exist_ok=True)
Image.fromarray(np.clip(z*17,0,255).astype('uint8')).save(folder/"模拟高程.png")
