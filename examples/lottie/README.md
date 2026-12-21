# Lottie example animations

These files are used by the Lottie player section of the Horus demo.

- `hamburger_arrow.json` - from the airbnb/lottie-android sample assets (Apache-2.0)
- `heart.json` - from the airbnb/lottie-android sample raw resources (Apache-2.0)
- `loading.json` - from the airbnb/lottie-android sample-compose raw resources (Apache-2.0)
- `bullseye.json` - from the airbnb/lottie-android sample raw resources (Apache-2.0)
- `lottie_logo.json` - from the airbnb/lottie-android sample assets, original name "Lottie Logo 1.json" (Apache-2.0)
- `shapes.json` - hand written showcase for rounded rectangles, ellipses, stars, polygons, fills, strokes and trim paths
- `horus_logo.json` - hand-written animated HorusUI logo with the eye emblem, wordmark, orbit arcs, glow and sparkles

## Limited Lottie support

The player is a partial Lottie implementation. Shape layers, groups, rect/ellipse/star/path geometry,
solid and gradient fills/strokes, trim paths, transforms, parenting, solids, precompositions and basic
alpha mattes are supported. Text, image layers, masks, effects, blend modes, merge paths, round corners,
offset paths, expressions and other advanced Lottie features are not supported and are skipped.
