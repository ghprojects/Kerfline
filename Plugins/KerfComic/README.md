# Kerf Comic

A comic-book look for any Unreal Engine 5.8 game, as a post-process written in C++ and HLSL. It needs no
material, asset or level change:

* **Ink outlines**: black lines on silhouettes and creases. They are found from the depth buffer (where its
  slope on screen breaks), so every mesh gets them, skinned and procedural ones too, with or without
  Substrate. They fade with distance so far-off detail does not turn into scribble.
* **Cel shading**: light flattened into a few bands, with soft edges. Hue, saturation and texture detail are
  kept; the band is picked from a slightly blurred brightness, so band edges follow light and shadow rather
  than texture grain.

The ink runs before the temporal upscaler (TSR/TAA smooths the lines), the cel shading after tonemapping.
The HUD and UMG draw on top, untouched. Cost: two full-screen passes, about 10 texture reads per pixel; no
measurable change at 1600×900 in the Kerfline demo.

## Install

1. Copy this folder into your project's `Plugins/` folder (C++ project, or the editor builds it for you).
2. Enable **Kerf Comic** (Edit → Plugins → Rendering), restart.
3. Turn it on: `r.KerfComic 1` in the console, or the Blueprint node **Set Comic Enabled**.

It draws on game views (including Play In Editor) only. Set `r.KerfComic.Editor 1` to see it in the
editor's level viewports too.

To have it on from the start, put this in `Config/DefaultEngine.ini`:

```ini
[SystemSettings]
r.KerfComic=1
```

## Settings (console variables)

| Variable | Default | What it does |
|---|---|---|
| `r.KerfComic` | 0 | 1: comic look on |
| `r.KerfComic.Editor` | 0 | 1: editor viewports too |
| `r.KerfComic.Outline` | 1.5 | Ink line width in pixels at 1080p (it scales with resolution). 0: no ink |
| `r.KerfComic.OutlineThreshold` | 0.5 | How sharp a crease must be to be inked. Lower: more lines |
| `r.KerfComic.InkFade` | 60 | Distance in metres by which lines have faded to `InkFar` |
| `r.KerfComic.InkFar` | 0.35 | Line strength far away (0..1) |
| `r.KerfComic.Bands` | 4 | Light bands of the cel shading. 0: none |
| `r.KerfComic.BandSoftness` | 0.08 | Band edges: 0 hard, 0.5 smooth |
| `r.KerfComic.CelStrength` | 0.85 | How far light is pulled into the bands (0..1) |
| `r.KerfComic.Saturation` | 1.15 | Colour boost (1: none) |

## Blueprint

`Set Comic Enabled`, `Is Comic Enabled`, `Toggle Comic` (returns whether it is now on), category **Kerf Comic**.

## Files

* `Source/KerfComic/Private/KfComicViewExtension.cpp`: the console variables, the two global shaders and
  the scene view extension that adds them to post-processing.
* `Source/KerfComic/Private/KerfComicModule.cpp`: maps `Shaders/` to `/KerfComicShaders` (the module loads
  at PostConfigInit, before shaders compile) and registers the extension.
* `Shaders/Private/KfComic.usf`: `InkPS` and `CelPS`.

## Limits

* Deferred renderer only (desktop and console, SM5 and up). On the mobile renderer it does nothing.
* Lines come from depth only: a crease between two parts at the same depth (a painted seam, a flat decal)
  gets no line.
* Translucent surfaces write no depth, so they are not inked.

## License

MIT, see `LICENSE`. No assets.
