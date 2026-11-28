# Restored window outer-pixel regression

Independent reviewer supplement for ASPECT-FIT and ASPECT-DRAG. The original approval and its test cases still apply. [Window sizing contract](LOCAL-WINDOW-ASPECT.md)

The first 16-group run sampled two pixels inside each edge. An additional sample at the bottom-center edge of the 1091×1455 rotated anamorphic viewport found a black pixel. The generated reference had colored content at that location. This supplement records how to detect the one-row regression.

1. At normal fit, sample the actual outermost pixel at the midpoint of each of the four straight client edges, with overlays hidden and the sample point visibly owned by the generated player. Keep the inner corner checks for orientation and crop. Compare the observed colors with independently decoded fixture colors. Exercise the rotated 3:4 anamorphic case and odd-sized 16:9 windows. Record exact client sizes, sample insets and test binary hashes.
2. For both displayed ratios, verify whole-pixel fit above and below the source raster size. Include a generated case whose original nearest-rounded dimensions produce a one-row or one-column discrepancy and confirm the corrected size fills. Exercise all resize anchors, repeated identical proposals and constrained monitor bounds.
3. Keep Windows-managed layouts and intentional zoom/pan under the original contract. Rounded desktop corners and encoded black content have separate physical causes; the straight-edge reference samples must contain distinguishable generated color.
