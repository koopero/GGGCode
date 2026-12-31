#pragma once

// Compile-time runtime composition. Applications may override any flag with a
// numeric -D...=0/1 build definition. Defaults preserve the full historical
// runtime.
#ifndef GGGPX_ENABLE
#define GGGPX_ENABLE 1
#endif

#ifndef GGGGX_ENABLE
#define GGGGX_ENABLE 1
#endif

#ifndef GGGTX_ENABLE
#define GGGTX_ENABLE 1
#endif

#ifndef GGGDX_ENABLE
#define GGGDX_ENABLE 1
#endif

// Streams (the S codes, docs/gggsx.md) fill and report through buffers, so
// they need ggggx; they are on wherever ggggx is unless turned off.
#ifndef GGGSX_ENABLE
#define GGGSX_ENABLE GGGGX_ENABLE
#endif

#if GGGSX_ENABLE && !GGGGX_ENABLE
#error "GGGSX_ENABLE requires GGGGX_ENABLE"
#endif

// gggax, text: its commands (docs/gggax.md), and buffers and streams of it
// (docs/runtime.md, "Text buffers"). ggggx and gggsx commands make those, so all
// are on wherever ggggx is unless turned off, when Text is an unknown storage. A quoted text in a condition or a
// P13 means the same either way.
#ifndef GGGAX_ENABLE
#define GGGAX_ENABLE GGGGX_ENABLE
#endif

#if GGGAX_ENABLE && !GGGGX_ENABLE
#error "GGGAX_ENABLE requires GGGGX_ENABLE"
#endif

// Circular trigonometry is a semantic graphics/operator capability. CORDIC is
// its fixed-point implementation; floating-point traits continue to use libm.
#ifndef GGGGX_TRIG_ENABLE
#define GGGGX_TRIG_ENABLE GGGGX_ENABLE
#endif

#ifndef GGGGX_CORDIC_ENABLE
#define GGGGX_CORDIC_ENABLE GGGGX_TRIG_ENABLE
#endif

#if GGGGX_TRIG_ENABLE && !GGGGX_ENABLE
#error "GGGGX_TRIG_ENABLE requires GGGGX_ENABLE"
#endif

#if GGGGX_CORDIC_ENABLE && !GGGGX_TRIG_ENABLE
#error "GGGGX_CORDIC_ENABLE requires GGGGX_TRIG_ENABLE"
#endif
