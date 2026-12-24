# Changelog

## 0.4.4

- added `XentTextStyle.slant` and `XentTextStyle.decorations`
  (`XENT_TEXT_DECO_UNDERLINE`, `XENT_TEXT_DECO_STRIKE`) and carried them in the
  display list through `XentDlCmd.u.text.style`; the encoded size of
  `XentDlCmd` is still 64 bytes;
- added `xent_minsize` to read back the minimum size of a node;
- destroying a subtree while an observer is running is now deferred until the
  reported tree change is finished instead of failing;
- made text style lookup and hashing cheaper;
- mingw release builds no longer carry unwind tables. Configure with
  `--unwind=y` to keep them.

### Breaking changes

| Change | Migration |
| --- | --- |
| The `*_ms` timing fields of `XentProfStats` are removed; the counters stay | Time layout from the outside with a profiler |
| `XentTextStyle` adds `slant` and `decorations`; `XentDlCmd.u.text` adds `style` | Rebuild `xent_display.h` consumers and zero-initialize `XentTextStyle` |

## 0.4.3

- added general vector path and elliptical rounded-rectangle primitives to the
  display list (`xent_display.h`): `XentPathVerb` (`MOVE`, `LINE`, `QUAD`,
  `CUBIC`, `ARC`, `CLOSE`), `XentFillRule` (`EVENODD`, `NONZERO`),
  `XentStrokeJoin`, `XENT_STROKE_CAP_TRIANGLE`, `XentStrokeStyle` (caps, join,
  `miter_limit` defaulting to `10.0f`, dash array and `dash_offset`),
  `xent_dl_fillrrectxy` / `xent_dl_strokerrectxy`, path construction and
  solid/linear-gradient fill and stroke commands (`xent_dl_pathbegin`,
  `xent_dl_pathmove`, `xent_dl_pathline`, `xent_dl_pathquad`,
  `xent_dl_pathcubic`, `xent_dl_patharc`, `xent_dl_pathclose`,
  `xent_dl_fillpath`, `xent_dl_fillpathgrad`, `xent_dl_strokepath`,
  `xent_dl_strokepathgrad`), `xent_dl_clone`, validated wire-format
  serialization (`xent_dl_encode` / `xent_dl_decode`, checking opcodes, bounds,
  and clip/transform/opacity stack pairing), path/float inspection
  (`xent_dl_npath`, `xent_dl_pathdata`, `xent_dl_floats`), and RTL mirroring of
  path coordinates and arc sweep direction in `xent_dl_mirror`;
- fixed intrinsic height measurement on wrapping horizontal `FLEX` containers so
  a constrained width uses the available main-axis extent instead of computing a
  single-line height that overlapped following siblings;
- normalized public and internal C symbol names across layout, core, and
  display-list APIs and resolved all Clang 23 and MSVC compiler warnings.

### Breaking changes

| Change | Migration |
| --- | --- |
| `xent_get_focusable` / `xent_set_focusable` renamed to `xent_focusable` / `xent_setfocusable` | Update focusability queries and setters |
| `xent_get_tabindex` / `xent_set_tabindex` renamed to `xent_tabindex` / `xent_settabindex` | Update tab-index queries and setters |
| `xent_has_layout_dirty` renamed to `xent_layout_dirty` | Update callers |
| `xent_layout_desired_size` renamed to `xent_desired_size` | Update callers |
| `xent_mark_paint_dirty` / `xent_sem_drain_dirty` renamed to `xent_dirty_paint` / `xent_sem_drain` | Update callers |
| `XentDlCmdKind`, `XentDlCmd`, and `XentStrokeCap` add vector path and xy-radius variants | Recompile `xent_display.h` consumers and zero-initialize `XentStrokeStyle` |

## 0.4.2

- added per-node BCP-47 language inheritance (`xent_setlang`, `xent_lang`,
  `xent_resolved_lang`). Passing `NULL` or `""` clears a node's override so it
  inherits from its ancestors again; changing the tag marks the subtree dirty
  for layout and semantics, and `xent_copystyle` copies it with the text state;
- added `locale` and `direction` to `XentTextMeasureReq`. Both the per-node
  intrinsic text cache and the context-wide text cache key on the resolved
  `locale` and `direction`, so ancestor language or reading-direction changes
  remeasure descendants;
- added `locale` to `XentTextStyle` and `locale_offset` / `locale_len` to
  `XentDlCmd.u.text` so display lists carry the resolved text locale.

### Breaking changes

| Change | Migration |
| --- | --- |
| `XentTextMeasureReq` includes `locale` and `direction` | Rebuild callers and zero-initialize `XentTextMeasureReq` or fill in both fields |
| `XentTextStyle` and `XentDlCmd.u.text` include `locale` / `locale_offset` / `locale_len` | Rebuild consumers of `xent_display.h` and zero-initialize `XentTextStyle` |

## 0.4.1

- the node store is split into a compact hot table and cold component pools
  that are allocated on demand. A node carries separate layout, paint and
  semantics dirty flags (`XENT_DIRTY_*`, `xent_mark_paint_dirty`,
  `xent_clear_dirty`, `xent_has_layout_dirty`), so a semantics change no longer
  forces a parent to lay out again. `xent_sem_drain_dirty` returns the nodes
  whose semantics changed;
- containers cache their measurement for several constraints, which removes
  the exponential re-measuring of nested auto-sized FLEX containers;
- node lifecycle events report destroy, reparent and collapse
  (`XENT_NODE_EVENT_*`);
- fixed text in a recycled virtual-list row laying out at zero width, one
  character per line. `xent_copystyle` kept pointers into a cold pool that the
  next component allocation could reallocate, and now copies the source
  components by value first;
- fixed the ISPC build, which still called a removed `flex_has_distribution`.

## 0.4.0

- added `xent_setcollapsed` / `xent_collapsed`: a collapsed node lays out as
  0x0, takes no place in its parent's flow (no gap, no grow share, no grid
  track or baseline contribution), and leaves its subtree unlaid;
- added `xent_layout_desired_size`, which measures a node's desired size for
  an available size without laying the tree out. Scratch memory used by the
  measurement is released before it returns;
- right-to-left layout mirrors like WinUI's FlowDirection: an RTL subtree lays
  out as LTR and then each child is mirrored inside its parent's border box,
  in all four protocols. Margins, padding and ABSOLUTE positions mirror with
  it, so `margin_l` / `padding_l` are the start edge;
- added `xent_dl_mirror`, which mirrors a display list inside a width: shapes
  and clips flip, transforms are conjugated, and text, images and shapes move
  without flipping their pixels. Mirrored text gains `XENT_DL_TEXT_RTL`, and
  text marked `XENT_DL_TEXT_MIRRORABLE` gains `XENT_DL_TEXT_FLIP`, which draws
  its glyphs flipped.

### Breaking changes

| Change | Migration |
| --- | --- |
| RTL FLEX no longer keeps margins and padding physical; they mirror with the layout | Swap left and right values that were meant to stay on a physical side |
| `xent_resolved_m` / `xent_resolved_p` no longer swap left and right in RTL | Read the start edge from the left fields |
| Yoga cases that use RTL with left or right edges are skipped as non-CSS | — |

## 0.3.3

- added `XENT_TEXT_TRIM_PATH_ELLIPSIS`: trims the middle of a path, keeping
  its start and the segment after the last `\` or `/`;
- inherited font size and weight through the tree: a NaN size or 0 weight on
  any node inherits from the nearest ancestor that sets one, defaulting to
  `XENT_FONT_SIZE_DEFAULT` (14) / `XENT_FONT_WEIGHT_DEFAULT` (400).
  `xent_fontsize` / `xent_fontweight` return the resolved values, and setting
  either on a container invalidates the text below it;
- added `frame` and `nine` (nine-grid insets) to the display-list image
  command, with `xent_dl_drawframe`;

### Breaking changes

| Change | Migration |
| --- | --- |
| Nodes default to an inherited font size and weight instead of 14 / 400 | Set the size or weight on the text node when an ancestor sets a different one |

## 0.3.2

- pinned every public enum to four bytes with `static_assert`, so bindings can
  treat them uniformly as `int32`;
- kept `long double`, `__int128` and bit-fields out of the public headers.

## 0.3.1

- added `xent_setscroller`: a flex container marked as a scroller lays its
  children out without shrinking them along the main axis, so content keeps its
  own extent instead of being compressed to the viewport;
- added style runs to text measurement: a request may carry a run array that
  tiles the text exactly, each run naming its own family, size, weight, stretch
  and slant;
- added text trimming policies and a line limit, and pinned when each is
  observable — never under an unconstrained or intrinsic measurement, and only
  where wrapping cannot absorb the overflow;
- added a `shape` backend slot producing positioned glyph runs through a
  Core-owned sink, plus `xent_text_shape()` and `xent_text_freeshape()`;
- added `first_baseline` to `XentTextMetrics`, and made baseline alignment use
  it instead of assuming a text node's baseline sat at 80% of its height;
- added `xent_setfontfamily`, `xent_settexttrim`, `xent_setmaxlines` and
  `xent_settextruns`; `xent_settext` now clears the node's runs, which index it;
- extended the text-cache key with the run array, family, trimming policy and
  line limit;
- added `XENT_ALLOC_TEXT` and `XENT_ALLOC_SEMANTICS` allocation sites and routed
  the text subsystem through the former, so allocation failures in text content,
  families, runs, the metrics cache and shaping are reachable by fault
  injection.

### Renamed

Public names now follow `<pkg>_<module>_<verbobject>` with `comp`/`ctrl` abbreviations.

| Old | New |
|---|---|
| `xent_dl_drawtext_style` | `xent_dl_drawtextstyle` |
| `xent_dl_fillrect_grad` | `xent_dl_fillrectgrad` |
| `xent_dl_pushclip_ellipse` | `xent_dl_pushclipellipse` |
| `xent_dl_pushclip_rect` | `xent_dl_pushcliprect` |
| `xent_dl_pushclip_rrect` | `xent_dl_pushcliprrect` |
| `xent_dl_strokerrect_grad` | `xent_dl_strokerrectgrad` |
| `xent_dump_layout_json` | `xent_dump_layoutjson` |
| `xent_dump_layout_text` | `xent_dump_layouttext` |
| `xent_dump_semantics_text` | `xent_dump_semanticstext` |
| `xent_is_simd_enabled` | `xent_simd_enabled` |
| `xent_make_node_id` | `xent_node_make` |
| `xent_set_tab_index` | `xent_set_tabindex` |
| `xent_get_tab_index` | `xent_get_tabindex` |
| `xent_text_backend_valid` | `xent_text_backendvalid` |

## 0.3.0

- made `XentNodeId` a generation-checked handle and retired slots whose
  generation would wrap;
- added ordered insert, move, and reparent operations;
- replaced node userdata/tag storage and the plugin registry with consumer
  sidecars and allocation-free lifecycle observers;
- added external measurement and immutable display-list contracts;
- made temporary layout storage use the context scratch allocator and exposed
  accurate profiling;
- promoted the 163-case Yoga conformance corpus and allocation fault injection
  into the test gate;
- made the ISPC backend a supported xmake configuration with scalar-equivalence
  tests;
- removed the unused shaping façade; shaping and drawing are Host concerns.
