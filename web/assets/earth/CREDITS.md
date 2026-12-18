# Earth imagery

The **Rocket Pod in Orbit** scene loads three equirectangular Earth maps at
runtime. They are the only external image assets in the project; every other
texture is generated in C++ at startup.

| File | Source | Credit / licence |
| --- | --- | --- |
| `earth-day-4096.jpg` | NASA GIBS / ESDIS, `BlueMarble_ShadedRelief_Bathymetry` (Blue Marble: land surface, ocean colour, sea ice and shaded relief/bathymetry) | NASA Earth Observatory / NASA GIBS. NASA imagery is generally not copyrighted and is free to use with credit. |
| `earth-night-4096.jpg` | NASA GIBS / ESDIS, `VIIRS_Black_Marble` (Black Marble, 2016 composite) | NASA Earth Observatory / NASA GIBS. |
| `earth-clouds-2048.jpg` | [Solar System Scope textures](https://www.solarsystemscope.com/textures/) — `2k_earth_clouds.jpg` | Solar System Scope, licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/). Based on NASA Earth observation data. |

Downloads were retrieved at 4096×2048 (day, night) and 2048×1024 (clouds) and
are served locally from this folder; nothing is fetched from the network at
runtime. The cloud map is drawn as a separate layer over the day map, while
the night map supplies city lights on the dark side of the terminator.

The NASA GIBS requests used for the local copies were:

```text
https://gibs.earthdata.nasa.gov/wms/epsg4326/best/wms.cgi
  ?SERVICE=WMS&REQUEST=GetMap&VERSION=1.1.1&STYLES=&FORMAT=image/jpeg
  &SRS=EPSG:4326&BBOX=-180,-90,180,90&WIDTH=4096&HEIGHT=2048
  &LAYERS=BlueMarble_ShadedRelief_Bathymetry

https://gibs.earthdata.nasa.gov/wms/epsg4326/best/wms.cgi
  ?SERVICE=WMS&REQUEST=GetMap&VERSION=1.1.1&STYLES=&FORMAT=image/jpeg
  &SRS=EPSG:4326&BBOX=-180,-90,180,90&WIDTH=4096&HEIGHT=2048
  &LAYERS=VIIRS_Black_Marble&TIME=2016-01-01
```

The cloud map was downloaded from
`https://www.solarsystemscope.com/textures/download/2k_earth_clouds.jpg`.
The page loads the maps into canvases and copies them into wasm-side
`TextureAsset`s once when the orbit scene is first built; it never requests the
remote sources.
